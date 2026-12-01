/*
 * wl_chm.o replacement (B45): channel manager.
 *
 * gChmCxt is a 0x60-byte BSS context: +0 ic, +4 duration, +8 timeout,
 * +0xc callback arg, +0x10 start callback, +0x14 completion callback,
 * +0x18 channel/0xff idle, +0x1c lock callback, +0x20 lock arg,
 * +0x24/+0x40 the two os_timers, +0x5c current channel, +0x5d lock
 * held, +0x5e lock priority.  The home channel is g_ic+0x68.
 *
 * Frequencies (MHz, 16-bit): ch 1..13 = ch*5+0x967,
 * ch 14.. = (ch-15)*20+0x9d0.
 */
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "net80211.h"

#ifdef NET80211_HOST_TEST
#include "test/net80211_host.h"
#endif

typedef void (*chm_cb)(uint32_t arg, uint32_t status);

struct ChmCxt {
	uint32_t ic;		/* +0x00 */
	uint32_t duration;	/* +0x04 */
	uint32_t timeout;	/* +0x08 */
	uint32_t cbarg;		/* +0x0c */
	chm_cb startcb;		/* +0x10 */
	chm_cb endcb;		/* +0x14 */
	uint8_t state;		/* +0x18: channel or 0xff idle */
	uint8_t pad18[3];
	chm_cb lockcb;		/* +0x1c */
	uint32_t lockarg;	/* +0x20 */
	uint8_t timer1[0x1c];	/* +0x24 */
	uint8_t timer2[0x1c];	/* +0x40 */
	uint8_t channel;	/* +0x5c */
	uint8_t lock;		/* +0x5d */
	uint8_t prio;		/* +0x5e */
	uint8_t pad5f;
};

#if UINTPTR_MAX == 0xffffffffu
_Static_assert(sizeof(struct ChmCxt) == 0x60, "gChmCxt layout");
#endif

static struct ChmCxt gChmCxt;

static void
chm_end_op_timeout(void *arg)
{
	(void)arg;
	chm_end_op(0);
}

void
chm_end_op(uint32_t status)
{
	chm_cb cb = gChmCxt.endcb;
	uint32_t arg = gChmCxt.cbarg;

	memset((uint8_t *)&gChmCxt + 4, 0, 0x18);
	gChmCxt.state = 0xff;
	if (cb != NULL)
		cb(arg, status);
}

void
chm_set_current_channel(uint32_t channel)
{
	uint32_t freq, base;

	channel &= 0xff;
	if (gChmCxt.channel == channel)
		return;
	if (channel < 0xe) {
		freq = channel * 5 + 0x967;
		base = 0x967;
	} else {
		freq = (channel - 0xf) * 0x14 + 0x9d0;
		base = 0x9d0;
	}
	freq &= 0xffff;
	(void)base;
	if (pm_rf_is_closed() == 0) {
		phy_change_channel(freq, 1, 0);
	} else {
		__wifi_task_suspend_all();
		wifi_pm_open_rf();
		phy_change_channel(freq, 1, 0);
		wifi_pm_close_rf();
		__wifi_task_resume_all();
	}
	vPortETSIntrLock();
	gChmCxt.channel = (uint8_t)channel;
	vPortETSIntrUnlock();
}

void
chm_init(void *ic)
{
	uint8_t channel;

	if (g_wifi_nvs[0] == 1)
		channel = 1;
	else
		channel = g_wifi_nvs[0x3ef];
	gChmCxt.ic = (uint32_t)(uintptr_t)ic;
	gChmCxt.state = 0xff;
	vPortETSIntrLock();
	((uint8_t *)ic)[0x68] = channel;
	BcnEb_update = 1;
	vPortETSIntrUnlock();
	chm_set_current_channel(channel);
	os_timer_setfn(gChmCxt.timer1, chm_end_op_timeout, NULL);
	os_timer_setfn(gChmCxt.timer2, chm_end_op_timeout, (void *)1);
}

int
chm_start_op(uint8_t channel, uint32_t duration, uint32_t timeout,
	     chm_cb startcb, chm_cb endcb, uint32_t cbarg)
{
	int ret = 3;

	if (gChmCxt.state != 0xff)
		return ret;
	gChmCxt.duration = duration;
	gChmCxt.state = channel;
	gChmCxt.timeout = timeout;
	gChmCxt.startcb = startcb;
	gChmCxt.endcb = endcb;
	gChmCxt.cbarg = cbarg;
	if (gChmCxt.channel != channel)
		chm_set_current_channel(channel);
	if (startcb != NULL)
		startcb(cbarg, 0);
	if (duration == 0) {
		if (timeout == 0) {
			memset((uint8_t *)&gChmCxt + 4, 0, 0x18);
			gChmCxt.state = 0xff;
			return 0;
		}
	} else if (duration < timeout) {
		os_timer_disarm(gChmCxt.timer1);
		os_timer_arm(gChmCxt.timer1, duration, 0);
	}
	os_timer_disarm(gChmCxt.timer2);
	os_timer_arm(gChmCxt.timer2, timeout, 0);
	return 0;
}

void
chm_cancel_op(void)
{
	if (gChmCxt.state != 0xff) {
		os_timer_disarm(gChmCxt.timer1);
		os_timer_disarm(gChmCxt.timer2);
		chm_end_op(4);
	}
	if (gChmCxt.lockcb != NULL)
		gChmCxt.lockcb(gChmCxt.lockarg, 4);
}

int
chm_acquire_lock(uint8_t prio, chm_cb cb, uint32_t arg)
{
	if (gChmCxt.lock) {
		if (gChmCxt.prio < prio)
			return 3;
		chm_cancel_op();
	}
	gChmCxt.lock = 1;
	gChmCxt.prio = prio;
	gChmCxt.lockcb = cb;
	gChmCxt.lockarg = arg;
	return 0;
}

void
chm_release_lock(void)
{
	gChmCxt.lockarg = 0;
	gChmCxt.lockcb = NULL;
	gChmCxt.lock = 0;
	gChmCxt.prio = 0;
}

void
chm_return_home_channel(void)
{
	if (gChmCxt.channel != g_ic[0x68])
		chm_set_current_channel(g_ic[0x68]);
}

uint8_t
chm_get_current_channel(void)
{
	return gChmCxt.channel;
}

int
chm_check_same_channel(void)
{
	return g_ic[0x68] == gChmCxt.channel;
}
