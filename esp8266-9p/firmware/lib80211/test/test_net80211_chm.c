/*
 * test_net80211_chm.c - Host tests for wl_chm.c (B45).
 *
 * Build (from firmware/lib80211):
 *   cc -std=c99 -Wall -Wextra -Werror -I. -DNET80211_HOST_TEST \
 *      -o /tmp/test_n11chm ieee80211_chm.c test/test_net80211_chm.c
 *   /tmp/test_n11chm
 */
#include <stdio.h>
#include <string.h>
#include <stdint.h>

#include "net80211.h"

static int fails;
#define CHECK(c) do { if (!(c)) { \
	printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

uint8_t g_ic[0x1b0];
static uint8_t nvs_area[0x500];
uint8_t *g_wifi_nvs = nvs_area;
uint8_t ccmp[8];
uint8_t BcnEb_update;

/* ---- stubs ------------------------------------------------------- */
static int n_disarm[2], n_arm[2];
static void *disarm_t[2], *arm_t[2];
static uint32_t arm_ms[2];
static int n_setfn;
static void *setfn_t[2], *setfn_fn[2], *setfn_arg[2];
static int rf_closed;
static int n_phy;
static uint32_t last_freq;
static int last_phy_a, last_phy_b;
static int n_open, n_close, n_susp, n_res, n_lock;

void os_timer_disarm(void *t)
{
	int i = (t == setfn_t[0]) ? 0 : 1;
	n_disarm[i]++;
	disarm_t[i] = t;
}
void os_timer_arm(void *t, uint32_t ms, int rep)
{
	int i = (t == setfn_t[0]) ? 0 : 1;
	(void)rep;
	n_arm[i]++;
	arm_t[i] = t;
	arm_ms[i] = ms;
}
void os_timer_setfn(void *t, void (*fn)(void *), void *arg)
{
	setfn_t[n_setfn] = t;
	setfn_fn[n_setfn] = (void *)fn;
	setfn_arg[n_setfn] = arg;
	n_setfn++;
}
int pm_rf_is_closed(void) { return rf_closed; }
void phy_change_channel(uint32_t f, int a, int b)
{ n_phy++; last_freq = f; last_phy_a = a; last_phy_b = b; }
void wifi_pm_open_rf(void) { n_open++; }
void wifi_pm_close_rf(void) { n_close++; }
void __wifi_task_suspend_all(void) { n_susp++; }
void __wifi_task_resume_all(void) { n_res++; }
void vPortETSIntrLock(void) { n_lock++; }
void vPortETSIntrUnlock(void) { n_lock--; }

static int s_calls, e_calls;
static uint32_t s_arg, s_status, e_arg, e_status;
static void start_cb(uint32_t a, uint32_t s)
{ s_calls++; s_arg = a; s_status = s; }
static void end_cb(uint32_t a, uint32_t s)
{ e_calls++; e_arg = a; e_status = s; }
static int l_calls;
static uint32_t l_arg, l_status;
static void lock_cb(uint32_t a, uint32_t s)
{ l_calls++; l_arg = a; l_status = s; }

static void
reset_all(void)
{
	memset(g_ic, 0, sizeof(g_ic));
	memset(nvs_area, 0, sizeof(nvs_area));
	memset(n_disarm, 0, sizeof(n_disarm));
	memset(n_arm, 0, sizeof(n_arm));
	n_setfn = n_phy = n_open = n_close = n_susp = n_res = n_lock = 0;
	rf_closed = 0;
	s_calls = e_calls = l_calls = 0;
	BcnEb_update = 0;
	chm_release_lock();
}

static void
test_init_and_channel(void)
{
	reset_all();
	nvs_area[0] = 1;
	chm_init(g_ic);
	CHECK(chm_get_current_channel() == 1);
	CHECK(g_ic[0x68] == 1);
	CHECK(BcnEb_update == 1);
	CHECK(n_phy == 1 && last_freq == (1 * 5 + 0x967) &&
	      last_phy_a == 1 && last_phy_b == 0);
	CHECK(n_setfn == 2);
	/* timer addresses are distinct and the callback is the timeout */
	CHECK(setfn_t[0] != setfn_t[1]);
	CHECK(setfn_fn[0] == setfn_fn[1]);
	CHECK(n_lock == 0);

	reset_all();
	nvs_area[0] = 0;
	nvs_area[0x3ef] = 6;
	chm_init(g_ic);
	CHECK(chm_get_current_channel() == 6);
	CHECK(g_ic[0x68] == 6);
	CHECK(last_freq == (6 * 5 + 0x967));

	/* second channel change: 13 and 14 use different bands */
	n_phy = 0;
	chm_set_current_channel(13);
	CHECK(n_phy == 1 && last_freq == (13 * 5 + 0x967));
	n_phy = 0;
	chm_set_current_channel(14);
	CHECK(n_phy == 1 && last_freq == ((14 - 15) * 20 + 0x9d0));
	n_phy = 0;
	chm_set_current_channel(14);	/* same channel: no PHY call */
	CHECK(n_phy == 0);

	/* RF closed path */
	reset_all();
	nvs_area[0] = 1;
	chm_init(g_ic);
	rf_closed = 1;
	n_phy = n_open = n_close = n_susp = n_res = 0;
	chm_set_current_channel(6);
	CHECK(n_susp == 1 && n_open == 1 && n_phy == 1 &&
	      n_close == 1 && n_res == 1);

	/* home channel */
	g_ic[0x68] = 11;
	n_phy = 0;
	chm_return_home_channel();
	CHECK(chm_get_current_channel() == 11 && n_phy == 1);
	CHECK(chm_check_same_channel() == 1);
	chm_set_current_channel(1);
	CHECK(chm_check_same_channel() == 0);
}

static void
test_start_op(void)
{
	reset_all();
	nvs_area[0] = 1;
	chm_init(g_ic);

	/* duration < timeout: both timers, start callback */
	CHECK(chm_start_op(6, 5, 10, start_cb, end_cb, 0x77) == 0);
	CHECK(s_calls == 1 && s_arg == 0x77 && s_status == 0);
	CHECK(n_arm[0] == 1 && arm_ms[0] == 5);
	CHECK(n_arm[1] == 1 && arm_ms[1] == 10);
	CHECK(chm_get_current_channel() == 6);

	/* busy */
	CHECK(chm_start_op(1, 1, 1, start_cb, end_cb, 0) == 3);

	/* finish and retry: duration 0, timeout 10 -> only timer2 */
	reset_all();
	nvs_area[0] = 1;
	chm_init(g_ic);
	CHECK(chm_start_op(6, 0, 10, start_cb, end_cb, 1) == 0);
	CHECK(n_arm[0] == 0 && n_arm[1] == 1 && arm_ms[1] == 10);

	/* both zero: immediate end, state idle */
	reset_all();
	nvs_area[0] = 1;
	chm_init(g_ic);
	CHECK(chm_start_op(6, 0, 0, start_cb, end_cb, 9) == 0);
	CHECK(s_calls == 1 && s_arg == 9);
	CHECK(chm_start_op(1, 0, 0, NULL, NULL, 0) == 0);	/* not busy */

	/* duration >= timeout: only timer2 */
	reset_all();
	nvs_area[0] = 1;
	chm_init(g_ic);
	CHECK(chm_start_op(6, 10, 5, NULL, end_cb, 3) == 0);
	CHECK(n_arm[0] == 0 && n_arm[1] == 1 && arm_ms[1] == 5);

	/* end_op uses the completion callback and clears the state */
	e_calls = 0;
	chm_end_op(7);
	CHECK(e_calls == 1 && e_arg == 3 && e_status == 7);
	CHECK(chm_start_op(6, 0, 0, NULL, NULL, 0) == 0);	/* idle again */

	/* cancel with acks and the lock callback */
	reset_all();
	nvs_area[0] = 1;
	chm_init(g_ic);
	CHECK(chm_acquire_lock(2, lock_cb, 0x55) == 0);
	CHECK(chm_start_op(6, 5, 10, start_cb, end_cb, 1) == 0);
	n_disarm[0] = n_disarm[1] = 0;
	chm_cancel_op();
	CHECK(n_disarm[0] == 1 && n_disarm[1] == 1);
	CHECK(e_calls == 1 && e_status == 4);
	CHECK(l_calls == 1 && l_arg == 0x55 && l_status == 4);
	CHECK(chm_start_op(6, 0, 0, NULL, NULL, 0) == 0);

	/* lock priority */
	reset_all();
	nvs_area[0] = 1;
	chm_init(g_ic);
	CHECK(chm_acquire_lock(3, lock_cb, 1) == 0);
	CHECK(chm_acquire_lock(5, lock_cb, 2) == 3);	/* lower priority */
	CHECK(chm_acquire_lock(2, lock_cb, 3) == 0);	/* preempts */
	chm_release_lock();
	CHECK(chm_acquire_lock(1, NULL, 0) == 0);
}

int
main(void)
{
	test_init_and_channel();
	test_start_op();
	if (fails == 0)
		printf("NET80211-CHM: ALL PASS\n");
	return fails != 0;
}
