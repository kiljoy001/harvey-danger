/*
 * ieee80211_proto.o replacement (B44): protocol attach, slot time,
 * ERP rate-set test, WME parameter push and the MLME connect helper.
 *
 * g_ic+0x10 flags: bit 0x40000 (proto attach), bit 0x400 (short slot).
 * g_ic+0x8 is the BSS node; its timer is at +0x4, the BSSID copy at
 * +0x7c, and the stored pointer at +0xc0.
 */
#include <stdint.h>
#include <string.h>
#include "net80211.h"

#define GIC \
	((uint8_t *)g_ic)

void
ieee80211_proto_attach(void *ic)
{
	*(uint32_t *)((uint8_t *)ic + 0x10) |= 0x00040000;
	ppRegisterTxCallback(ieee80211_tx_mgt_cb, 2);
}

void
ieee80211_set_shortslottime(void *ic, int on)
{
	uint32_t v = *(uint32_t *)((uint8_t *)ic + 0x10);

	if (on)
		v |= 0x400;
	else
		v &= ~0x400u;
	*(uint32_t *)((uint8_t *)ic + 0x10) = v;
}

/*
 * True when the rate set contains all seven 802.11b/g basic rates, in
 * the order of the blob's .rodata2.1 table (2,4,11,22,12,24,48 in
 * 0.5 Mb/s units).  A rate above the wanted one before it is found
 * fails the test.
 */
int
ieee80211_iserp_rateset(const uint8_t *rs)
{
	static const uint32_t basic[] = { 2, 4, 11, 22, 12, 24, 48 };
	uint32_t n = rs[0];
	unsigned i;

	if (n < 7)
		return 0;
	for (i = 0; i < sizeof(basic) / sizeof(basic[0]); i++) {
		const uint8_t *p = rs;

		for (;;) {
			uint32_t r;

			if ((uint32_t)(p - rs) >= n)
				return 0;
			r = p[1] & 0x7f;
			if (r == basic[i])
				break;
			p++;
			if (basic[i] < r)
				return 0;
		}
	}
	return 1;
}

void
ieee80211_wme_initparams(void)
{
}

void
ieee80211_wme_updateparams(void *unused, const uint8_t *params)
{
	const uint8_t *p = params + 2;
	int i;

	(void)unused;
	for (i = 0; i < 4; i++) {
		ic_set_ac_param((uint8_t)i, p[0], p[1], p[2], p[3]);
		p += 6;
	}
}

void
ieee80211_mlme_connect_bss(void *bssid, uint32_t p2, uint32_t p3)
{
	uint8_t *ni = *(uint8_t **)(GIC + 8);
	uint32_t state = 2, arg = 0xb0, timeout;

	*(uint32_t *)(ni + 0xc0) = (uint32_t)(uintptr_t)bssid;
	p2 &= 0xff;
	p3 &= 0xff;
	memcpy(ni + 0x7c, bssid, 6);
	if (p3 == 0) {
		arg = (p2 == 0) ? 0 : 0x20;
		state = 3;
	}
	ieee80211_sta_new_state(g_ic, (int)state, (int)arg);

	os_timer_disarm(ni + 4);
	os_timer_setfn(ni + 4, cnx_auth_timeout, NULL);
	timeout = (g_ic[0x18a] == 6) ? 0x1f40 : 1000;
	os_timer_arm(ni + 4, timeout, 0);
}
