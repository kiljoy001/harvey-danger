/*
 * wdev.c - Clean-room ESP8266 WDEV (wdev.o replacement).
 *
 * Transliterated from the xtensa disassembly and Ghidra decompiles
 * in re/inventory/b42/ (object) and the linked-image cross-check in
 * re/B42-WDEV.md.  The blob's arithmetic, write order, memw barriers
 * and quirks are kept; every register address below is cited in the
 * B42 register table.
 *
 * No blob or SDK code is linked here.  Undefined symbols are the same
 * ones the blob object referenced: the ROM chain builder, the heap,
 * the pp/lmac/esf clean-room objects and the SDK log/timer helpers.
 */

#include <stdint.h>
#include <stddef.h>
#include <string.h>

#include "wdev.h"

#ifdef WDEV_HOST_TEST
#include "test/wdev_host.h"
#define REG32(a)	(*wdev_host_reg((uint32_t)(a)))
#define REGP(a)		((void *)wdev_host_reg((uint32_t)(a)))
#define MEMW()		((void)0)
#else

extern uint8_t g_ic[];
extern uint8_t g_wifi_menuconfig[];
extern const uint8_t ieee80211_ethbroadcast[6];

extern void *_heap_caps_malloc(uint32_t size, uint32_t caps,
			       const char *file, int line);
extern void *_heap_caps_zalloc(uint32_t size, uint32_t caps,
			       const char *file, int line);
extern void _heap_caps_free(void *p, const char *file, int line);
extern uint32_t heap_caps_get_dram_free_size(void);
extern void lldesc_build_chain(void *desc, uint32_t desc_size, void *buf,
			       uint32_t buf_len, uint32_t buf_size,
			       uint32_t flag, void *out0, void *out1);
extern void *esf_rx_buf_alloc(int type);
extern int32_t pp_post(uint32_t type, uint32_t arg);
extern void lmacRxDone(void *node);
extern void lmac_set_status(uint32_t ac, uint32_t status);
extern void lmacProcessTxSuccess(uint32_t ac, uint8_t arg);
extern void lmacProcessTxRtsError(uint32_t code, uint32_t ac);
extern void lmacProcessCtsTimeout(uint32_t ac);
extern void lmacProcessAckTimeout(uint32_t ac);
extern void lmacProcessTxError(uint32_t code, uint32_t ac);
extern uint32_t chm_get_current_channel(void);
extern int16_t phy_get_bb_freqoffset(void);
extern uint32_t esp_log_early_timestamp(void);
extern void esp_log_write(int level, const char *tag, const char *fmt, ...);
extern int ets_printf(const char *fmt, ...);
extern void ets_delay_us(uint32_t us);
extern void vPortETSIntrLock(void);
extern void vPortETSIntrUnlock(void);
extern int printf(const char *fmt, ...);
extern void *memcpy(void *d, const void *s, size_t n);
extern int memcmp(const void *a, const void *b, size_t n);

#define REG32(a)	(*(volatile uint32_t *)(uintptr_t)(a))
#define REGP(a)		((void *)(uintptr_t)(a))
#define MEMW()		__asm__ volatile ("memw" ::: "memory")
#endif /* !WDEV_HOST_TEST */

#define WDEV_FILE	"wdev.c"

/* ------------------------------------------------------------------ */
/* Register bank (0x3ff20000-0x3ff21fff).  Roles are in B42.           */
#define WDEV_MAC_CTRL		0x3ff20004	/* MAC enable, bit31 */
#define WDEV_RX_QUEUE_HEAD	0x3ff20014	/* HW RX queue head */
#define WDEV_RX_LINK		0x3ff2001c	/* RX link/doorbell */
#define WDEV_RX_STATUS		0x3ff20038	/* RX status byte */
#define WDEV_FIQ_RX_DONE	0x3ff20c1c	/* RX-done status */
#define WDEV_FIQ_NOW		0x3ff20c20	/* FIQ status word */
#define WDEV_INT_STATUS		0x3ff20c18	/* FIQ status/ack */
#define WDEV_INT_CLEAR		0x3ff20c24	/* status ack register */
#define WDEV_TX_STATUS		0x3ff20c84	/* TX completion word */
#define WDEV_TX_RATE		0x3ff20e04	/* TX rate/retry status */
#define WDEV_MAC_TIMER		0x3ff20c00	/* free-running MAC count */
#define WDEV_TIMER_TXOP		0x3ff210fc	/* TXOP timestamp */
#define WDEV_TIMER_RX		0x3ff21100	/* RX timestamp */
#define WDEV_RX_MODE_0		0x3ff20800
#define WDEV_RX_MODE_1		0x3ff20804
#define WDEV_RX_KEYMAP		0x3ff2080c	/* key-present bitmap */
#define WDEV_KEY_BASE		0x3ff21400	/* 25 x 0x28 key entries */
#define WDEV_KEY_MAX		25
#define WDEV_RXBA_BASE		0x3ff2014c	/* per-AC, stride -0x18 */

/* ------------------------------------------------------------------ */
/* Globals (sections from the blob object; defaults from .data)        */
uint8_t wDevCtrl[0x2c];		/* COMMON in the blob */
uint8_t NMIIrqIsOn = 0;
uint8_t WdevTimOffSet[8] = { 0 };
uint32_t WDEV_INTEREST_EVENT = 0x2c8803;
uint32_t sniffer_enable = 0;

static uint32_t wDev_sniffer_max_len_filter = 0x5dc;
static uint32_t wDev_sniffer_payload_data_len = 0x70;
static uint32_t wDev_sniffer_min_len_filter;
static uint32_t g_sniffer_filter = 5;
static uint32_t g_sniffer_ctrl_pkt_filter;
static uint8_t is_enable_recv;
static uint32_t BcnInterval = 0x19000;
static uint32_t BcnSendTick;
static uint32_t MacTimerCb[2];
static uint32_t rxbufbit;
static uint8_t *frontdata;
static uint8_t *extradata;
static uint8_t *hwtxrxbuf;

#define CTRL8(off)	(wDevCtrl[(off)])
#define CTRLP(off)	(*(void **)(wDevCtrl + (off)))
#define CTRL32(off)	(*(uint32_t *)(wDevCtrl + (off)))

/* ------------------------------------------------------------------ */

static void
wdev_init_hwbuf(void)
{
	uint32_t n_rx, n_tx, n_extra, size, buf_size, desc_size;
	uint8_t *base, *rx_desc, *rx_buf, *tx_desc, *tx_buf, *p;
	uint32_t out[2];

	n_rx = g_wifi_menuconfig[2];
	n_tx = g_wifi_menuconfig[1];
	n_extra = g_wifi_menuconfig[0x11];
	buf_size = *(uint32_t *)(g_wifi_menuconfig + 8);
	desc_size = *(uint32_t *)(g_wifi_menuconfig + 4);
	if (hwtxrxbuf == NULL) {
		size = n_rx * buf_size + n_tx * desc_size +
		       *(uint32_t *)(g_wifi_menuconfig + 0xc) +
		       (n_tx + n_rx) * 12 + n_extra * 16;
		hwtxrxbuf = _heap_caps_zalloc(size, 4, WDEV_FILE, 0x47f);
		if (hwtxrxbuf == NULL) {
			esp_log_write(1, "wifi",
				      "malloc hwbuf len:%d failed\n", size);
			return;
		}
	}
	base = hwtxrxbuf;
	rx_desc = base;
	rx_buf = rx_desc + n_rx * 12;
	frontdata = rx_buf;
	extradata = rx_buf + n_rx * buf_size;
	tx_desc = extradata + *(uint32_t *)(g_wifi_menuconfig + 0xc);
	tx_buf = tx_desc + n_tx * 12;

	/* chain #1: RX blocks; head lands in wDevCtrl+4 */
	lldesc_build_chain(rx_desc, n_rx * 12, frontdata, n_rx * buf_size,
			   buf_size, 1, wDevCtrl + 4, out);
	p = CTRLP(4);
	*(void **)((uint8_t *)(uintptr_t)out[0] + 8) = p;
	do {
		uint8_t *d = p;

		wDev_Set_hwrxdescbit(d);
		p = *(uint8_t **)(d + 8);
	} while (p != CTRLP(4));

	/* chain #2: the cfg[0x11] block; outputs to wDevCtrl+0x18/+0x1c */
	lldesc_build_chain(tx_buf + n_tx * desc_size, n_extra * 12,
			   tx_buf + n_tx * desc_size + n_extra * 12,
			   n_extra * 4, 4, 0,
			   wDevCtrl + 0x18, wDevCtrl + 0x1c);

	/* chain #3: TX descriptors; head lands in wDevCtrl+0x20 */
	CTRL32(0x10) = 0;
	MEMW();
	CTRL32(0x0c) = (uint32_t)(uintptr_t)(wDevCtrl + 0x14);
	MEMW();
	CTRL32(0x08) = (CTRL32(0x08) & 0xfffff000) | 4;
	MEMW();
	MEMW();
	CTRL32(0x08) |= 0x80000000;
	MEMW();
	MEMW();
	CTRL32(0x08) &= 0xbfffffff;
	MEMW();
	MEMW();
	CTRL32(0x08) &= 0xdfffffff;

	lldesc_build_chain(tx_desc, n_tx * 12, tx_buf, n_tx * desc_size,
			   desc_size, 1, wDevCtrl + 0x20, out);
	/* The blob fills the second output descriptor's link from
	 * wDevCtrl+0x20 after chain #3 (linked literal 0x40264970). */
	*(void **)((uint8_t *)(uintptr_t)out[0] + 8) = CTRLP(0x20);
	MEMW();
	REG32(0x3ff20080) = (uint32_t)(uintptr_t)rx_desc;
	MEMW();
	REG32(0x3ff2007c) = (uint32_t)(uintptr_t)extradata;
	MEMW();
	REG32(0x3ff20088) = (uint32_t)(uintptr_t)tx_desc;
	MEMW();
	REG32(0x3ff20084) = (uint32_t)(uintptr_t)(tx_buf + n_tx * desc_size);
	MEMW();
	MEMW();
	REG32(0x3ff20000) = REG32(0x3ff20000) & 0xffffff00;
	MEMW();
	REG32(0x3ff20008) = (uint32_t)(uintptr_t)CTRLP(4);
	REG32(0x3ff2000c) = g_wifi_menuconfig[0] ? CTRL32(0x20) :
		(uint32_t)(uintptr_t)(wDevCtrl + 8);
	CTRL8(0) = 0;
	MEMW();
	REG32(0x3ff20010) = 0;
	MEMW();
	MEMW();
	REG32(0x3ff20000) = REG32(0x3ff20000) & 0xdfffffff;
}

void
wDev_Option_Init(void)
{
	uint32_t v;

	REG32(0x3ff20c88) = REG32(0x3ff20c88) | 0x8084a000;
	MEMW();
	MEMW();
	REG32(0x3ff20c88) = REG32(0x3ff20c88) & 0xffdfbff7;
	MEMW();
	MEMW();
	REG32(0x3ff20c90) = REG32(0x3ff20c90) | 8;
	MEMW();
	MEMW();
	REG32(0x3ff20c94) = REG32(0x3ff20c94) | 3;
	MEMW();
	MEMW();
	REG32(0x3ff20e08) = REG32(0x3ff20e08) & 0xffffff0f;
	MEMW();
	MEMW();
	v = REG32(0x3ff20c68);
	MEMW();
	v = (((v >> 16) + 0x12) & 0xff) << 16 | (v & 0xff00ffff);
	REG32(0x3ff20c68) = v;
	MEMW();
	MEMW();
	REG32(0x3ff20c6c) = (REG32(0x3ff20c6c) & 0xffffff00) | 0x16;
	MEMW();
	MEMW();
	REG32(0x3ff20c6c) = (REG32(0x3ff20c6c) & 0xffff00ff) | 0x1600;
	MEMW();
	MEMW();
	REG32(0x3ff20c14) = (REG32(0x3ff20c14) & 0xfffff000) | 0xf0;
	MEMW();
	MEMW();
	REG32(0x3ff20c14) = REG32(0x3ff20c14) | 0x80000000;
	MEMW();
	MEMW();
	REG32(0x3ff20c14) = REG32(0x3ff20c14) | 0x40000000;
}

void
wDev_Enable_Beacon_Tsf(void)
{
	MEMW();
	MEMW();
	REG32(0x3ff21058) = REG32(0x3ff21058) | 0xc4000000;
}

void
wDev_Disable_Beacon_Tsf(void)
{
	MEMW();
	MEMW();
	REG32(0x3ff21058) = REG32(0x3ff21058) & 0x3bffffff;
}

void
wDev_Set_Beacon_Int(uint32_t interval)
{
	BcnInterval = interval;
}

void
wDev_Reset_TBTT(void)
{
	wDev_Disable_Beacon_Tsf();
	BcnSendTick = 0;
	MEMW();
	REG32(0x3ff2105c) = 0;
	MEMW();
	REG32(0x3ff21060) = 0;
	wDev_Enable_Beacon_Tsf();
}

void
wDev_Get_Next_TBTT(void)
{
	uint32_t interval = BcnInterval;
	uint32_t next;

	do {
		next = BcnSendTick + interval;
		BcnSendTick = next;
		MEMW();
	} while (interval < (uint32_t)(next - REG32(0x3ff21048)));
}

void
wDev_MacTimSetFunc(uint32_t fn)
{
	MEMW();
	MEMW();
	REG32(0x3ff21014) = REG32(0x3ff21014) | 0x80000000;
	MacTimerCb[0] = fn;
}

void
wDev_MacTimArm(int32_t delta)
{
	uint32_t now, hi;

	vPortETSIntrLock();
	MEMW();
	MEMW();
	now = REG32(0x3ff21004);
	MEMW();
	hi = REG32(0x3ff21008);
	if (REG32(0x3ff21008) != hi) {
		MEMW();
		now = REG32(0x3ff21004);
	}
	if ((uint32_t)(now + (uint32_t)delta) <= now)
		hi++;
	MEMW();
	REG32(0x3ff2109c) = now + (uint32_t)delta;
	MEMW();
	REG32(0x3ff210a0) = hi;
	MEMW();
	MEMW();
	REG32(0x3ff21098) = REG32(0x3ff21098) | 0x80000000;
	vPortETSIntrUnlock();
}

void
wDev_MacTim1SetFunc(uint32_t fn)
{
	MEMW();
	MEMW();
	REG32(0x3ff21058) = REG32(0x3ff21058) | 0x80000000;
	MacTimerCb[1] = fn;
}

void
wDev_MacTim1Arm(int32_t delta)
{
	uint32_t now, hi;

	vPortETSIntrLock();
	MEMW();
	MEMW();
	now = REG32(0x3ff21048);
	MEMW();
	hi = REG32(0x3ff2104c);
	if (REG32(0x3ff2104c) != hi) {
		MEMW();
		now = REG32(0x3ff21048);
	}
	if ((uint32_t)(now + (uint32_t)delta) <= now)
		hi++;
	MEMW();
	REG32(0x3ff210cc) = now + (uint32_t)delta;
	MEMW();
	REG32(0x3ff210d0) = hi;
	MEMW();
	MEMW();
	REG32(0x3ff210c8) = REG32(0x3ff210c8) | 0x80000000;
	vPortETSIntrUnlock();
}

void
wDevForceAck6M(uint8_t force)
{
	MEMW();
	REG32(0x3ff2040c) = force ? 0x70b00 : 0x70c07;
}

void
wDev_EnableTransmit(uint32_t ac, uint32_t aifs, uint32_t backoff)
{
	int base = (int)(ac & 0xff) * -0x18;

	(void)aifs;
	MEMW();
	REG32((uint32_t)(base + 0x3ff20dc0)) = (backoff & 0x3ff) << 12;
	MEMW();
	MEMW();
	REG32((uint32_t)(base + 0x3ff20dc4)) =
		REG32((uint32_t)(base + 0x3ff20dc4)) | 0xc0000000;
}

/* ------------------------------------------------------------------ */
/* MAC / BSSID / RX policy                                             */

static uint32_t
mac_lo(const uint8_t *m)
{
	return (uint32_t)m[0] | (uint32_t)m[1] << 8 |
	       (uint32_t)m[2] << 16 | (uint32_t)m[3] << 24;
}

static uint32_t
mac_hi(const uint8_t *m)
{
	return (uint32_t)m[4] | (uint32_t)m[5] << 8;
}

void
wDev_SetMacAddress(uint8_t ifidx, const uint8_t *mac)
{
	uint32_t base;

	if (ifidx == 0) {
		MEMW();
		REG32(0x3ff20c48) = mac_lo(mac);
		MEMW();
		REG32(0x3ff20c4c) = mac_hi(mac);
		MEMW();
		REG32(0x3ff20c58) = 0xffffffff;
		base = 0x3ff20c5c;
	} else {
		MEMW();
		REG32(0x3ff20c50) = mac_lo(mac);
		MEMW();
		REG32(0x3ff20c54) = mac_hi(mac);
		MEMW();
		REG32(0x3ff20c60) = 0xffffffff;
		base = 0x3ff20c64;
	}
	MEMW();
	REG32(base) = 0xffff;
	MEMW();
	MEMW();
	REG32(base) = REG32(base) | 0x00010000;
}

void
wDev_SetBssid(uint8_t ifidx, const uint8_t *mac)
{
	uint32_t clear, set, loreg, hireg;

	if (ifidx == 0) {
		MEMW();
		MEMW();
		REG32(0x3ff20c3c) = REG32(0x3ff20c3c) & 0xfffeffff;
		MEMW();
		REG32(0x3ff20c28) = mac_lo(mac);
		MEMW();
		REG32(0x3ff20c2c) = mac_hi(mac);
		loreg = 0x3ff20c3c;
		hireg = 0x3ff20c38;
		set = 0x3ff20c3c;
		clear = 0;
	} else {
		MEMW();
		MEMW();
		REG32(0x3ff20c44) = REG32(0x3ff20c44) & 0xfffeffff;
		MEMW();
		REG32(0x3ff20c30) = mac_lo(mac);
		MEMW();
		REG32(0x3ff20c34) = mac_hi(mac);
		loreg = 0x3ff20c44;
		hireg = 0x3ff20c40;
		set = 0x3ff20c44;
		clear = 0;
	}
	(void)clear;
	MEMW();
	REG32(hireg) = 0xffffffff;
	MEMW();
	REG32(loreg) = 0xffff;
	MEMW();
	MEMW();
	REG32(set) = REG32(set) | 0x00010000;
}

void
wDev_SetRxPolicy(int policy, uint8_t ifidx, const uint8_t *bssid)
{
	if (policy == 0) {
		uint32_t r = (ifidx == 0) ? 0x3ff20c3c : 0x3ff20c44;

		MEMW();
		MEMW();
		REG32(r) = REG32(r) & 0xfffeffff;
	} else if (policy == 1 || (policy == 2 && bssid != NULL)) {
		const uint8_t *m = (policy == 1) ? ieee80211_ethbroadcast : bssid;

		wDev_SetBssid(ifidx, m);
	}
}

/* ------------------------------------------------------------------ */
/* Key table                                                           */

static uint32_t
key_slot(int slot)
{
	return WDEV_KEY_BASE + (uint32_t)slot * 0x28;
}

void
wDev_Get_KeyEntry(uint32_t *alg, uint8_t *bit24, uint32_t *keyid,
		  uint8_t *mac6, int slot, void *keydata, uint32_t keylen)
{
	uint32_t w0, w1, a;

	MEMW();
	w0 = REG32(key_slot(slot));
	MEMW();
	w1 = REG32(key_slot(slot) + 4);
	mac6[0] = (uint8_t)w0;
	mac6[1] = (uint8_t)(w0 >> 8);
	mac6[2] = (uint8_t)(w0 >> 16);
	mac6[3] = (uint8_t)(w0 >> 24);
	mac6[4] = (uint8_t)w1;
	mac6[5] = (uint8_t)(w1 >> 8);
	*bit24 = (uint8_t)((w1 >> 24) & 1);
	*keyid = w1 >> 30;
	a = (w1 >> 18) & 7;
	if (((w1 >> 16) & 3) == 1 && a == 1)
		a = 5;
	*alg = a;
	memcpy(keydata, REGP(key_slot(slot) + 8), keylen);
}

void
wDev_remove_KeyEntry(uint32_t slot)
{
	uint32_t i;

	MEMW();
	MEMW();
	REG32(WDEV_RX_KEYMAP) = REG32(WDEV_RX_KEYMAP) & ~(1u << (slot & 31));
	MEMW();
	for (i = 0; i < 10; i++) {
		MEMW();
		REG32(key_slot((int)slot) + i * 4) = 0;
	}
}

void
wDev_Insert_KeyEntry(uint32_t alg, uint32_t ifidx, uint8_t keyid,
		     const uint8_t *mac, uint32_t keyidx, const void *keydata,
		     uint32_t keylen)
{
	uint32_t a = alg & 0xff;
	uint32_t maclo = mac_lo(mac);
	uint32_t machi = mac_hi(mac);
	uint32_t ifi = ifidx & 0xff;
	uint32_t extra = 0;
	uint32_t slottype;
	uint32_t w1, mask;
	uint32_t slot;

	if (a == 5) {
		a = 1;
		extra = 1;
		slottype = 7;
		if (keyidx == 2) {
			MEMW();
			if ((REG32(0x3ff2147c) >> 30) == (keyid & 3))
				wDev_remove_KeyEntry(3);
		}
	} else {
		if (keyidx == 2) {
			MEMW();
			if ((REG32(0x3ff2147c) >> 30) == (keyid & 3))
				wDev_remove_KeyEntry(3);
		}
		if (a == 1)
			slottype = 7;
		else if ((int)keyidx >= 6)
			slottype = 2;
		else
			slottype = 6;
	}
	if (ifi < 2 && keyidx > 1 &&
	    ((1u << (keyidx & 31)) &
	     REG32((uint32_t)(uintptr_t)(g_ic + ifi * 4 + 0x158))) != 0)
		slottype = 3;

	MEMW();
	REG32(key_slot((int)keyidx)) = maclo;
	w1 = machi | ((ifi & 1) << 24) |
	     (((uint32_t)keyid & 3) << 30) |
	     (extra << 16) | ((a & 7) << 18) | ((slottype & 7) << 21);
	MEMW();
	REG32(key_slot((int)keyidx) + 4) = w1;
	MEMW();
	mask = 1u << (keyidx & 31);
	MEMW();
	REG32(WDEV_RX_KEYMAP) = REG32(WDEV_RX_KEYMAP) | mask;
	if (ifi < 2 && keyidx > 1) {
		uint32_t o = (ifi + 8) * 4 + 4;

		CTRL32(o) = CTRL32(o) | mask;
	}
	(void)slot;
	slot = key_slot((int)keyidx) + 8;
	memcpy(REGP(slot), keydata, keylen);
}

void
wDev_remove_KeyEntry_all_cnx(uint32_t ifidx)
{
	uint32_t mask;
	int i;

	mask = ~REG32((uint32_t)(uintptr_t)(g_ic + (ifidx & 0xff) * 4 + 0x158)) &
	       CTRL32((ifidx & 0xff) * 4 + 0x24);
	for (i = 0; i < WDEV_KEY_MAX; i++) {
		if ((mask & (1u << (i & 31))) != 0)
			wDev_remove_KeyEntry((uint32_t)i);
	}
}

void
wDev_Crypto_Conf(uint8_t ifidx, uint32_t alg, uint8_t gtk)
{
	uint32_t r = (ifidx == 0) ? WDEV_RX_MODE_0 : WDEV_RX_MODE_1;

	MEMW();
	REG32(r) = 0x00010303;
	if ((alg & 0xfb) == 1) {
		MEMW();
		MEMW();
		REG32(r) = REG32(r) | 0x10000000;
	}
	if (gtk) {
		MEMW();
		MEMW();
		REG32(r) = REG32(r) | 0x00020000;
	}
}

void
wDev_Crypto_Disable(uint32_t ifidx)
{
	uint32_t r = ((ifidx & 0xff) == 0) ? WDEV_RX_MODE_0 : WDEV_RX_MODE_1;
	uint32_t m = CTRL32((ifidx & 0xff) * 4 + 0x24);

	MEMW();
	REG32(r) = 0x00030000;
	MEMW();
	MEMW();
	REG32(WDEV_RX_KEYMAP) = REG32(WDEV_RX_KEYMAP) & ~m;
}

void
wDev_AddRXBA(uint32_t ac, const uint8_t *addr, uint32_t tid,
	     uint32_t start_seq, uint32_t win)
{
	int base = (int)(ac & 0xff) * -0x18;

	MEMW();
	REG32((uint32_t)(base + 0x3ff20154)) = mac_lo(addr);
	MEMW();
	REG32((uint32_t)(base + 0x3ff20150)) = mac_hi(addr);
	MEMW();
	REG32((uint32_t)(base + 0x3ff20158)) =
		((win & 0x7f) << 13) | (start_seq & 0xfff);
	MEMW();
	REG32((uint32_t)(base + 0x3ff2014c)) =
		((tid & 0xf) << 12) | 0xc0000005;
}

void
wDev_RemoveRXBA(uint32_t ac)
{
	int base = (int)(ac & 0xff) * -0x18;

	MEMW();
	REG32((uint32_t)(base + 0x3ff20154)) = 0;
	MEMW();
	REG32((uint32_t)(base + 0x3ff20150)) = 0;
	MEMW();
	REG32((uint32_t)(base + 0x3ff20158)) = 0;
	MEMW();
	REG32((uint32_t)(base + 0x3ff2014c)) = 0;
}

/* ------------------------------------------------------------------ */
/* Promiscuous / sniffer filters                                       */

void
wDev_set_promiscuous_filter(const uint8_t *f)
{
	uint8_t b0 = f[0], b1 = f[1], b2 = f[2], b3 = f[3];

	(void)b0;
	g_sniffer_filter = (uint32_t)b0 | (uint32_t)b1 << 8 |
			   (uint32_t)b2 << 16 | (uint32_t)b3 << 24;
}

void
wDev_get_promiscuous_filter(uint8_t *f)
{
	f[0] = (uint8_t)g_sniffer_filter;
	f[1] = (uint8_t)(g_sniffer_filter >> 8);
	f[2] = (uint8_t)(g_sniffer_filter >> 16);
	f[3] = (uint8_t)(g_sniffer_filter >> 24);
}

void
wDev_set_promiscuous_ctrl_filter(const uint8_t *f)
{
	uint8_t b0 = f[0], b1 = f[1], b2 = f[2], b3 = f[3];

	(void)b0;
	g_sniffer_ctrl_pkt_filter = (uint32_t)b0 | (uint32_t)b1 << 8 |
				    (uint32_t)b2 << 16 | (uint32_t)b3 << 24;
}

void
wDev_get_promiscuous_ctrl_filter(uint8_t *f)
{
	f[0] = (uint8_t)g_sniffer_ctrl_pkt_filter;
	f[1] = (uint8_t)(g_sniffer_ctrl_pkt_filter >> 8);
	f[2] = (uint8_t)(g_sniffer_ctrl_pkt_filter >> 16);
	f[3] = (uint8_t)(g_sniffer_ctrl_pkt_filter >> 24);
}

void
esp_wifi_set_promiscuous_data_len(uint32_t len)
{
	wDev_sniffer_payload_data_len = (len > 0x5dc) ? 0x5dc : len;
}

void
esp_wifi_get_promiscuous_data_len(uint32_t *out)
{
	if (out != NULL)
		*out = wDev_sniffer_payload_data_len;
}

void
esp_wifi_set_promiscuous_len_filter(uint32_t min, uint32_t max)
{
	if (max < 0x5dd)
		wDev_sniffer_max_len_filter = max;
	else
		wDev_sniffer_max_len_filter = 0x5dc;
	wDev_sniffer_min_len_filter = min;
}

void
esp_wifi_get_promiscuous_len_filter(uint32_t *out_min, uint32_t *out_max)
{
	if (out_min != NULL && out_max != NULL) {
		uint32_t v = wDev_sniffer_min_len_filter;

		*out_min = v;
		*out_max = v;	/* blob reads the same global twice */
	}
}

int
esp_wifi_set_recv_data_frame_payload(uint8_t on)
{
	is_enable_recv = on;
	return 0;
}

int
esp_wifi_get_recv_data_frame_payload(uint8_t *on)
{
	*on = is_enable_recv;
	return 0;
}

/* ------------------------------------------------------------------ */
/* RX descriptor bookkeeping                                           */

static inline uint32_t
rx_ring_span(void)
{
	return (uint32_t)g_wifi_menuconfig[2] * 12;
}

void
wDev_Set_hwrxdescbit(void *desc)
{
	int idx = (int)((uint8_t *)desc - hwtxrxbuf) / 12;
	uint32_t q = (uint32_t)idx & 0xff;
	uint32_t slot = q ? q : (uint32_t)g_wifi_menuconfig[2];

	*(void **)(hwtxrxbuf + (slot - 1) * 12 + 8) = desc;
	rxbufbit |= 1u << (idx & 31);
}

void
wDev_Clear_hwrxdescbit(void *desc)
{
	int idx = (int)((uint8_t *)desc - hwtxrxbuf) / 12;
	uint32_t q = (uint32_t)idx & 0xff;
	uint32_t slot = q ? q : (uint32_t)g_wifi_menuconfig[2];

	*(void **)(hwtxrxbuf + (slot - 1) * 12 + 8) = NULL;
	rxbufbit &= ~(1u << (idx & 31));
}

int
RxNodeNum(void)
{
	uint32_t v;

	vPortETSIntrLock();
	v = rxbufbit;
	v = v - ((v >> 1) & 0xdb6db6db);
	v = v - ((v >> 2) & 0x49249249);
	v = ((v >> 3) + v) & 0xc71c71c7;
	vPortETSIntrUnlock();
	while (v > 0x3f)
		v = (v >> 6) + (v & 0x3f);
	return (int)(v & 0xff);
}

uint8_t
wDev_hwbuf_cnt(void)
{
	uint32_t x = (rxbufbit << (g_wifi_menuconfig[2] & 0x1f)) | rxbufbit;
	uint8_t n = 0;

	while (x != 0) {
		x = (x >> 1) & x;
		n = (uint8_t)((n + 1) & 0xff);
	}
	return n;
}

void
wDev_Check_And_Move_hwbuf(void)
{
	uint8_t *head = CTRLP(4);
	uint8_t *d1, *d2;
	uint32_t y, x, m, n;
	uint32_t shift;

	if (head == NULL)
		goto work;
	MEMW();
	if ((int32_t)*(uint32_t *)head >= 0)
		goto work;
	d1 = *(uint8_t **)(head + 8);
	if (d1 == NULL)
		goto work;
	MEMW();
	if ((int32_t)*(uint32_t *)d1 >= 0)
		goto work;
	d2 = *(uint8_t **)(d1 + 8);
	if (d2 == NULL)
		goto work;
	MEMW();
	if ((int32_t)*(uint32_t *)d2 >= 0)
		goto work;
	return;

work:
	x = (rxbufbit << (g_wifi_menuconfig[2] & 0x1f)) | rxbufbit;
	do {
		y = x;
		x = y & (y >> 1);
	} while (x != 0);
	shift = (uint32_t)(-(int32_t)(g_wifi_menuconfig[2] & 0x1f)) & 0x1f;
	m = (0xffffffffu >> shift) & y;
	n = 0;
	while (m != 0) {
		n = (n + 1) & 0xff;
		m >>= 1;
	}
	if (n != 0) {
		uint8_t *np = hwtxrxbuf + (n - 1) * 12;

		MEMW();
		if (head != (uint8_t *)REG32(WDEV_RX_LINK)) {
			CTRLP(4) = np;
			MEMW();
			REG32(0x3ff20008) = (uint32_t)(uintptr_t)np;
		}
	}
}

void
wDev_recycle_hw_rx_buf(void *vesf)
{
	uint32_t *eb = (uint32_t *)vesf;
	uint32_t *d;
	int i, n;

	vPortETSIntrLock();
	d = (uint32_t *)(uintptr_t)eb[0];
	n = (int)(uint16_t)eb[2];
	for (i = 0; i < n; i++) {
		uint32_t w = *d;

		MEMW();
		if (((w >> 24) & 0x1f) != 0) {
			MEMW();
			MEMW();
			MEMW();
			w = (w & 0xe0ffffff) |
			    (((((w >> 24) & 0x1f) + 0x1f) & 0x1f) << 24);
			*d = w;
		}
		MEMW();
		if (((*d >> 24) & 0x1f) == 0) {
			MEMW();
			MEMW();
			*d = *d & 0xbfffffff;
			MEMW();
			MEMW();
			*d = *d & 0xdfffffff;
			MEMW();
			MEMW();
			MEMW();
			*d = (*d & 0xff000fff) | ((*d & 0xfff) << 12);
			MEMW();
			MEMW();
			*d = *d | 0x80000000;
			wDev_Set_hwrxdescbit(d);
		}
		d += 3;
		if (hwtxrxbuf + rx_ring_span() <= (uint8_t *)d)
			d = (uint32_t *)(uintptr_t)hwtxrxbuf;
	}
	if ((*(uint32_t *)(uintptr_t)eb[10] & 0x10) != 0)
		_heap_caps_free((void *)(uintptr_t)eb[4], WDEV_FILE, 0x45f);
	wDev_Check_And_Move_hwbuf();
	vPortETSIntrUnlock();
}

void
wDev_debug_rx_buf(void)
{
	uint32_t *d = (uint32_t *)(uintptr_t)hwtxrxbuf;
	uint32_t *start = d;

	printf("WDEVRXTXOPTION = 0x%08x\n", REG32(0x3ff20c90));
	printf("head: 0x%08x\n", (uint32_t)(uintptr_t)CTRLP(4));
	do {
		MEMW();
		MEMW();
		MEMW();
		MEMW();
		MEMW();
		MEMW();
		printf("size:%d, len:%d, off:%d, sosf:%d, eof:%d, "
		       "owner:%d, buf:0x%08x, next:0x%08x\n",
		       *d & 0xfff, (*d >> 12) & 0xfff,
		       (*d >> 24) & 0x1f, (*d >> 29) & 1,
		       (*d >> 30) & 1, *d >> 31, d[1], d[2]);
		d += 3;
	} while (d != start + (uint32_t)g_wifi_menuconfig[2] * 3);
}

void
print_rx_buff(void)
{
	uint32_t *d = (uint32_t *)(uintptr_t)hwtxrxbuf;
	uint32_t *start = d;

	printf("r h: %p\n", (void *)(uintptr_t)CTRLP(4));
	do {
		MEMW();
		MEMW();
		MEMW();
		MEMW();
		MEMW();
		MEMW();
		printf("%08x: s: %04d l: %04d of: %d so:%d eo:%d o:%d "
		       "b:%08x\n", (uint32_t)(uintptr_t)d, *d & 0xfff,
		       (*d >> 12) & 0xfff, (*d >> 24) & 0x1f,
		       (*d >> 29) & 1, (*d >> 30) & 1, *d >> 31, d[1]);
		d += 3;
	} while (d < start + (uint32_t)g_wifi_menuconfig[2] * 3);
}

/* ------------------------------------------------------------------ */
/* Sniffer                                                             */

void
wdev_set_sniffer_addr(const uint8_t *mac)
{
	MEMW();
	MEMW();
	REG32(0x3ff2006c) = REG32(0x3ff2006c) | 1;
	MEMW();
	MEMW();
	REG32(0x3ff2006c) = REG32(0x3ff2006c) | 2;
	MEMW();
	MEMW();
	REG32(0x3ff2006c) = REG32(0x3ff2006c) | 4;
	wDev_SetMacAddress(0, mac);
}

void
wdev_disable_unicast_pkt(void)
{
	MEMW();
	REG32(0x3ff20c48) = 0xffffffff;
	MEMW();
	REG32(0x3ff20c4c) = 0xffff;
	MEMW();
	REG32(0x3ff20c58) = 0xffffffff;
	MEMW();
	REG32(0x3ff20c5c) = 0x1ffff;
	MEMW();
	REG32(0x3ff20c28) = 0xffffffff;
	MEMW();
	REG32(0x3ff20c2c) = 0xffff;
	MEMW();
	REG32(0x3ff20c38) = 0xffffffff;
	MEMW();
	REG32(0x3ff20c38) = 0x1ffff;
	MEMW();
	MEMW();
	REG32(0x3ff2006c) = REG32(0x3ff2006c) | 1;
	MEMW();
	MEMW();
	REG32(0x3ff2006c) = REG32(0x3ff2006c) | 2;
}

void
wdev_go_sniffer(void)
{
	uint32_t v;

	CTRL8(0) = 1;
	MEMW();
	REG32(0x3ff2000c) = CTRL32(0x20);
	MEMW();
	MEMW();
	REG32(0x3ff20c88) = REG32(0x3ff20c88) | 0x40000;
	MEMW();
	MEMW();
	REG32(0x3ff20800) = REG32(0x3ff20800) | 0x3000000;
	MEMW();
	MEMW();
	REG32(0x3ff20800) = REG32(0x3ff20800) & 0xfffeffff;
	MEMW();
	MEMW();
	REG32(0x3ff20804) = REG32(0x3ff20804) | 0x3000000;
	MEMW();
	MEMW();
	REG32(0x3ff20804) = REG32(0x3ff20804) & 0xfffeffff;
	if (is_enable_recv == 0) {
		MEMW();
		REG32(0x3ff20c58) = 0;
		MEMW();
		REG32(0x3ff20c5c) = 0x00010000;
		MEMW();
		REG32(0x3ff20c38) = 0;
		v = 0xfffeffff;
	} else {
		MEMW();
		MEMW();
		REG32(0x3ff20c5c) = REG32(0x3ff20c5c) & 0xfffeffff;
		MEMW();
		v = REG32(0x3ff20c3c) & 0xfffeffff;
	}
	MEMW();
	REG32(0x3ff20c3c) = v;
	vPortETSIntrLock();
	v = WDEV_INTEREST_EVENT;
	WDEV_INTEREST_EVENT = v | 0xc;
	MEMW();
	REG32(0x3ff20c18) = v | 0xc;
	vPortETSIntrUnlock();
	MEMW();
	MEMW();
	REG32(0x60009d44) = REG32(0x60009d44) & 0xdbffffff;
	ets_delay_us(0x3a98);
	MEMW();
	MEMW();
	REG32(0x3ff20c94) = REG32(0x3ff20c94) & 0xfffffffe;
}

void
wdev_exit_sniffer(void)
{
	uint32_t v;

	if (CTRL8(0) == 0)
		return;
	MEMW();
	MEMW();
	REG32(0x3ff20c94) = REG32(0x3ff20c94) | 1;
	MEMW();
	MEMW();
	REG32(0x60009d44) = REG32(0x60009d44) | 0x24000000;
	vPortETSIntrLock();
	v = WDEV_INTEREST_EVENT;
	WDEV_INTEREST_EVENT = v & 0xfffffff3;
	MEMW();
	REG32(0x3ff20c18) = v & 0xfffffff3;
	vPortETSIntrUnlock();
	MEMW();
	REG32(0x3ff20c58) = 0xffffffff;
	MEMW();
	REG32(0x3ff20c5c) = 0x1ffff;
	MEMW();
	REG32(0x3ff20c38) = 0xffffffff;
	MEMW();
	REG32(0x3ff20c3c) = 0xffff;
	MEMW();
	MEMW();
	REG32(0x3ff20800) = REG32(0x3ff20800) & 0xfcffffff;
	MEMW();
	MEMW();
	REG32(0x3ff20800) = REG32(0x3ff20800) | 0x00010000;
	MEMW();
	MEMW();
	REG32(0x3ff20804) = REG32(0x3ff20804) & 0xfcffffff;
	MEMW();
	MEMW();
	REG32(0x3ff20804) = REG32(0x3ff20804) | 0x00010000;
	MEMW();
	MEMW();
	REG32(0x3ff20c88) = REG32(0x3ff20c88) & 0xfffbffff;
	MEMW();
	REG32(0x3ff2000c) = 0;
	CTRL8(0) = 0;
}

/* ------------------------------------------------------------------ */
/* Initialisation / diagnostics                                        */

void
wDev_Initialize(void)
{
	uint32_t z = 0;

	MEMW();
	REG32(WDEV_INT_STATUS) = 0;
	MEMW();
	REG32(WDEV_INT_CLEAR) = 0xffffffff;
	wDev_Option_Init();
	MEMW();
	REG32(WDEV_RX_MODE_0) = 0x00030000;
	MEMW();
	REG32(WDEV_RX_MODE_1) = 0x00030000;
	wDev_Insert_KeyEntry(3, 0, 0, ieee80211_ethbroadcast, 0,
			     ieee80211_ethbroadcast, 6);
	wDev_Insert_KeyEntry(3, 1, 0, ieee80211_ethbroadcast, 1,
			     ieee80211_ethbroadcast, 6);
	MEMW();
	REG32(0x3ff20808) = z;
	wdev_init_hwbuf();
	MEMW();
	REG32(0x3ff20400) = 0x76503210;
	MEMW();
	REG32(0x3ff20404) = 0xbbbbbbbb;
	MEMW();
	REG32(0x3ff20408) = 0xbbbbbbbb;
	MEMW();
	MEMW();
	REG32(0x3ff2006c) = REG32(0x3ff2006c) | 0x707;
	MEMW();
	MEMW();
	REG32(0x3ff2006c) = REG32(0x3ff2006c) & 0xffffffef;
	MEMW();
	MEMW();
	REG32(0x3ff2006c) = REG32(0x3ff2006c) & 0xffffefff;
	wDev_SetRxPolicy(0, 0, NULL);
	wDev_SetRxPolicy(0, 1, NULL);
	MEMW();
	REG32(WDEV_INT_STATUS) = WDEV_INTEREST_EVENT;
	MEMW();
	MEMW();
	REG32(0x3ff20178) = REG32(0x3ff20178) | 2;
	MEMW();
	MEMW();
	REG32(WDEV_MAC_CTRL) = REG32(WDEV_MAC_CTRL) & 0x7fffffff;
}

void
wdev_reg_store(void *dst, const void *src, int count)
{
	uint32_t *d = (uint32_t *)dst;
	const uint32_t *s = (const uint32_t *)src;

	for (;;) {
		count--;
		if (count == -1)
			break;
		MEMW();
		*d = *s;
		d++;
		s++;
	}
}

void
wdev_reg_restore(void *dst, const void *src, int count)
{
	uint32_t *d = (uint32_t *)dst;
	const uint32_t *s = (const uint32_t *)src;

	for (;;) {
		count--;
		if (count == -1)
			break;
		MEMW();
		*d = *s;
		d++;
		s++;
	}
}

void
wdev_hw_mac_reset(void)
{
	uint32_t *buf;
	uint32_t acs[8];
	uint32_t *r;
	int i;

	/* The blob calls _heap_caps_malloc(0x169, 2) but stores
	 * 0x169 words (0x5a4 bytes): a latent heap overflow.  We
	 * allocate the size the code uses; see B42 open items. */
	buf = _heap_caps_malloc(0x169 * 4, 2, WDEV_FILE, 0xb91);
	if (buf == NULL)
		return;
	MEMW();
	REG32(WDEV_MAC_CTRL) = REG32(WDEV_MAC_CTRL) & 0x7fffffff;
	wdev_reg_store(buf, REGP(0x3ff20000), 0x77);
	wdev_reg_store(buf + 0x77, REGP(0x3ff20400), 9);
	wdev_reg_store(buf + 0x80, REGP(0x3ff20800), 0x0c);
	wdev_reg_store(buf + 0x8c, REGP(0x3ff20c00), 0x96);
	wdev_reg_store(buf + 0x122, REGP(0x3ff21000), 0x47);
	r = (uint32_t *)REGP(0x3ff20158);
	for (i = 0; i < 8; i++) {
		MEMW();
		acs[i] = *r >> 20;
		r -= 6;
	}
	MEMW();
	MEMW();
	REG32(0x60000d48) = REG32(0x60000d48) | 2;
	MEMW();
	MEMW();
	REG32(0x60000d48) = REG32(0x60000d48) & 0xfffffffd;
	MEMW();
	MEMW();
	REG32(0x3ff20c70) = REG32(0x3ff20c70) | 0xf0;
	wdev_reg_restore(REGP(0x3ff20000), buf, 0x77);
	wdev_reg_restore(REGP(0x3ff20400), buf + 0x77, 9);
	wdev_reg_restore(REGP(0x3ff20800), buf + 0x80, 0x0c);
	wdev_reg_restore(REGP(0x3ff20c00), buf + 0x8c, 0x96);
	wdev_reg_restore(REGP(0x3ff21000), buf + 0x122, 0x47);
	r = (uint32_t *)REGP(0x3ff20158);
	for (i = 0; i < 8; i++) {
		MEMW();
		MEMW();
		*r = (acs[i] & 0xfff) | (*r & 0xfffff000);
		r -= 6;
	}
	MEMW();
	REG32(0x3ff20c78) = 0;
	MEMW();
	REG32(0x3ff20178) = 2;
	MEMW();
	MEMW();
	REG32(0x3ff20c70) = REG32(0x3ff20c70) & 0xffffff0f;
	wdev_init_hwbuf();
	_heap_caps_free(buf, WDEV_FILE, 0xbed);
	MEMW();
	MEMW();
	REG32(WDEV_MAC_CTRL) = REG32(WDEV_MAC_CTRL) | 0x80000000;
}

void
wdev_print_mac(void)
{
	uint32_t *buf = _heap_caps_malloc(0x169 * 4, 2, WDEV_FILE, 0xc01);

	if (buf == NULL)
		return;
	wdev_reg_store(buf, REGP(0x3ff20000), 0x77);
	wdev_reg_store(buf + 0x77, REGP(0x3ff20400), 9);
	wdev_reg_store(buf + 0x80, REGP(0x3ff20800), 0x0c);
	wdev_reg_store(buf + 0x8c, REGP(0x3ff20c00), 0x96);
	wdev_reg_store(buf + 0x122, REGP(0x3ff21000), 0x47);
	_heap_caps_free(buf, WDEV_FILE, 0xc12);
}


/* ------------------------------------------------------------------ */
/* FIQ dispatcher                                                      */

#define WDEV_ASSERT(line) do { \
		ets_printf("%s %u\n", "dev", (unsigned)(line)); \
		for (;;) { } \
	} while (0)

extern void *wifi_sta_rx_probe_req;

static void
rx_desc_reset(uint32_t *d)
{
	MEMW();
	*d = *d & 0xbfffffff;
	MEMW();
	MEMW();
	*d = *d & 0xdfffffff;
	MEMW();
	MEMW();
	MEMW();
	*d = (*d & 0xff000fff) | ((*d & 0xfff) << 12);
	MEMW();
	MEMW();
	*d = *d | 0x80000000;
	wDev_Set_hwrxdescbit(d);
}

static uint32_t
hdr_len(const uint32_t *h)
{
	if ((h[0] & 0xc000) != 0)
		return (h[1] >> 8) & 0xffff;
	return (h[0] >> 16) & 0xfff;
}

void
wDev_ProcessFiq(void)
{
	uint32_t saved, status, tx, w, rate, c, drop, special, mode;
	uint32_t hwhead, ts, tsfoff, chan, freq, len, i, n;
	uint32_t *d, *d2, *h, *m, *r;
	uint8_t *base, *ring_end;

	NMIIrqIsOn++;
	MEMW();
	saved = REG32(WDEV_INT_STATUS);
	MEMW();
	status = REG32(WDEV_FIQ_NOW);
	MEMW();
	tx = REG32(WDEV_TX_STATUS);
	MEMW();
	REG32(WDEV_INT_STATUS) = 0;

	if ((status & 0x8000000) != 0) {
		if (MacTimerCb[0] != 0)
			((void (*)(void))(uintptr_t)MacTimerCb[0])();
		if (NMIIrqIsOn > 1) {
			do {
				MEMW();
				REG32(0x3ff00000) = 0;
				MEMW();
			} while (REG32(0x3ff00000) != 0);
			NMIIrqIsOn--;
			MEMW();
			REG32(WDEV_INT_CLEAR) = 0x8000000;
			MEMW();
			REG32(WDEV_INT_STATUS) = 0x8000000;
			return;
		}
		MEMW();
		REG32(WDEV_INT_CLEAR) = 0x8000000;
		status &= 0xf7ffffff;
	}
	if (NMIIrqIsOn == 1) {
		MEMW();
		REG32(WDEV_INT_STATUS) = 0x8000000;
	}
	if (status == 0)
		goto fiq_exit;
	if ((status & 0x4000000) != 0 && MacTimerCb[1] != 0)
		((void (*)(void))(uintptr_t)MacTimerCb[1])();
	if (CTRL8(0) == 0) {
		MEMW();
		REG32(WDEV_INT_CLEAR) = status;
	}

	/* TX completion status (bits 16..19 AC, 28..31 result). */
	if ((status & 0xf0000) != 0 && (status & 0x80000) != 0) {
		uint32_t ac = (tx >> 8) & 0xf;
		uint32_t res = tx >> 28;
		uint32_t rateb = 0x7f;

		if (ac > 7 && ac != 10)
			WDEV_ASSERT(0x5d0);
		MEMW();
		if ((REG32(WDEV_TX_RATE) & 0x1000000) != 0)
			rateb = (REG32(WDEV_TX_RATE) >> 16) & 0xff;
		lmac_set_status(ac, res);
		switch (res) {
		case 0:
			lmacProcessTxSuccess(ac, (uint8_t)rateb);
			break;
		case 1:
			lmacProcessTxRtsError((tx >> 16) & 0xff, ac);
			break;
		case 2:
			lmacProcessCtsTimeout(ac);
			break;
		case 4:
			lmacProcessTxError((tx >> 16) & 0xff, ac);
			break;
		case 5:
			lmacProcessAckTimeout(ac);
			break;
		default:
			WDEV_ASSERT(0x5f3);
		}
	}

	/* "NOW" timestamp events. */
	if ((status & 0xc) == 8) {
		MEMW();
		ts = REG32(WDEV_TIMER_TXOP);
now_again:
		MEMW();
		if ((uint32_t)(REG32(WDEV_MAC_TIMER) - ts) < 0x1e)
			goto now_check;
		MEMW();
		{
			int due = ((REG32(WDEV_FIQ_RX_DONE) & 4) == 0);

			if (!due) {
				MEMW();
				due = (0x1d < (uint32_t)(REG32(WDEV_TIMER_RX) - ts));
			}
			if (due) {
				MEMW();
				if (7 < ((REG32(0x3ff201d4) >> 8) & 0xff)) {
				MEMW();
				MEMW();
				REG32(0x3ff20c70) = REG32(0x3ff20c70) & 0xfffffffd;
				do {
					MEMW();
				} while ((REG32(WDEV_FIQ_RX_DONE) & 4) == 0);
				MEMW();
				REG32(WDEV_INT_CLEAR) = 4;
				MEMW();
				if (0x3d < ((REG32(WDEV_RX_STATUS) - 0x42) & 0xff) &&
				    (g_sniffer_filter & 8) != 0) {
					d = *(uint32_t **)((uint8_t *)CTRLP(4) + 4);
					len = hdr_len(d);
					if (len <= wDev_sniffer_max_len_filter &&
					    len >= wDev_sniffer_min_len_filter &&
					    heap_caps_get_dram_free_size() > 0x7ff) {
						m = _heap_caps_malloc(0x14, 4, WDEV_FILE, 0xa19);
						if (m != NULL) {
							uint32_t line = 0xa24;

							memcpy(m + 2, d, 0xc);
							MEMW();
							if (ts == REG32(WDEV_TIMER_TXOP) &&
							    (m[2] & 0xc000) != 0 &&
							    (((m[3] & 0x80) != 0 ||
							      ((m[3] & 0x7f) > 7)) &&
							     (m[3] & 0x7f) < 0x20)) {
								chan = chm_get_current_channel();
								m[1] = (uint32_t)(uintptr_t)(m + 2);
								m[4] = (m[4] & 0xfff0ffff) |
								       ((chan & 0xf) << 16);
								m[0] = 3;
								if (pp_post(9, (uint32_t)(uintptr_t)m) != 1) {
									line = 0xa37;
									goto now_free;
								}
							}
now_free:
							_heap_caps_free(m, WDEV_FILE, (int)line);
						}
					}
				}
					MEMW();
					MEMW();
					REG32(0x3ff20c70) = REG32(0x3ff20c70) | 2;
				}
			}
		}
		goto after_rx_done;
now_check:
		MEMW();
		if ((REG32(WDEV_FIQ_RX_DONE) & 4) != 0)
			goto after_rx_done;
		goto now_again;
	}

	/* RX-done queue (aggregation / promiscuous copy). */
	if ((status & 0x104) == 4) {
		MEMW();
		ts = REG32(WDEV_TIMER_RX);
		MEMW();
		c = REG32(WDEV_RX_STATUS) & 0xff;
		if (0x3d < ((c - 0x42) & 0xff)) {
			d = *(uint32_t **)((uint8_t *)CTRLP(4) + 4);
			len = hdr_len(d);
			if (len <= wDev_sniffer_max_len_filter &&
			    len >= wDev_sniffer_min_len_filter &&
			    heap_caps_get_dram_free_size() > 0x7ff) {
				uint32_t w1 = d[1];
				uint32_t agg = d[0] & 0xc000;

				if (agg == 0 ||
				    ((w1 & 0x80) == 0 && (w1 & 0x7f) < 8 &&
				     (w1 & 0x40000000) == 0)) {
					if (((w1 >> 27) & 1) != 1 && c == 0x41) {
						uint32_t f = *(uint8_t *)((uint8_t *)d + 0xc) & 0xf;
						uint32_t typ = 0, fmask;
						uint8_t *r8 = (uint8_t *)d;

						if (f == 0) {
							typ = 0;
							fmask = 1;
							if ((*(uint8_t *)(r8 + 0xc) & 0xf0) != 0x80 &&
							    (*(uint8_t *)(r8 + 0xc) & 0xf0) != 0x40)
								fmask = 1;
						} else if (f == 4) {
							typ = 1;
							fmask = 2;
						} else {
							fmask = 0x14;
							typ = 2;
							if (f == 8)
								fmask = 4;
						}
						if ((fmask & g_sniffer_filter) != 0) {
							uint32_t flen = agg ? ((w1 >> 8) & 0xffff) :
								((d[0] >> 16) & 0xfff);

							len = flen < wDev_sniffer_max_len_filter ?
								flen : wDev_sniffer_max_len_filter;
							n = len + 0xc;
							m = _heap_caps_malloc(len + 0x14, 4,
									      WDEV_FILE, 0x994);
							if (extradata < (uint8_t *)d + n)
								memcpy(extradata, frontdata,
								       (uint8_t *)d + n - extradata);
							if (m != NULL) {
								memcpy(m + 2, d, n);
								m[1] = (uint32_t)(uintptr_t)(m + 2);
								m[0] = typ;
								if (pp_post(9, (uint32_t)(uintptr_t)m) == 1)
									goto after_rx_done;
								_heap_caps_free(m, WDEV_FILE, 0x9a5);
							}
						}
					}
				} else if ((g_sniffer_filter & 8) != 0) {
					m = _heap_caps_malloc(0x14, 4, WDEV_FILE, 0x9b1);
					if (m != NULL) {
						uint32_t ml = (uint32_t)(uintptr_t)(m + 2);
						uint32_t line = 0x9bc;

						memcpy(m + 2, d, 0xc);
						MEMW();
						if ((uint32_t)(REG32(WDEV_TIMER_TXOP) - ts) > 999 &&
						    (m[2] & 0xc000) != 0 &&
						    (((m[3] & 0x80) != 0 ||
						      ((m[3] & 0x7f) > 7) ||
						      (m[3] & 0x40000000) != 0) &&
						     (m[3] & 0x7f) < 0x20)) {
							m[1] = ml;
							m[0] = 3;
							chan = chm_get_current_channel();
							m[4] = (m[4] & 0xfff0ffff) |
							       ((chan & 0xf) << 16);
							if (pp_post(9, (uint32_t)(uintptr_t)m) != 1) {
								line = 0x9cf;
								goto after_rx_done;
							}
						}
						_heap_caps_free(m, WDEV_FILE, (int)line);
					}
				}
			}
		}
	}

after_rx_done:
	/* RX ring: deliver completed frames, refill descriptors. */
	if ((status & 0x100) == 0)
		goto after_ring;
	MEMW();
	ts = REG32(WDEV_TIMER_TXOP);
	MEMW();
	hwhead = REG32(WDEV_RX_QUEUE_HEAD);
	tsfoff = *(uint32_t *)WdevTimOffSet;
	base = hwtxrxbuf;
	ring_end = base + (uint32_t)g_wifi_menuconfig[2] * 12;
	d = CTRLP(4);

	if (CTRL8(0) != 0) {
		/* Sniffer copy: walk the TX descriptor chain and post
		 * each padded frame to pp (B42, 0x40106d70..).  Only the
		 * register-level shape is host-tested; see device list. */
		uint32_t typ, fmask;
		uint32_t *sd = (uint32_t *)(uintptr_t)CTRLP(0x20);
		uint32_t *sh = *(uint32_t **)((uint8_t *)sd + 4);

		h = sh;
		rate = *(uint8_t *)((uint8_t *)sh + 0xc);
		typ = rate & 0xf;
		if (typ == 0) {
			fmask = 1;
			if ((rate & 0xf0) == 0x80)
				fmask = 0x40;
			else if ((rate & 0xf0) == 0x40)
				fmask = 0x80;
			else if ((rate & 0xf0) != 0x50)
				fmask = typ;
		} else if (typ == 4) {
			typ = 1;
			fmask = 2;
		} else {
			fmask = 0x14;
			typ = 2;
			if ((rate & 0xf) == 8)
				fmask = 4;
		}
		if ((g_sniffer_filter & fmask) == 0)
			fmask = 0;
		if (fmask != 0) {
			if ((h[1] & 0x8000000) == 0)
				len = hdr_len(h);
			else
				len = (**(uint32_t **)((uint8_t *)CTRLP(0x20) + 4) >> 8) & 0xfff;
			if (len <= wDev_sniffer_max_len_filter &&
			    len >= wDev_sniffer_min_len_filter &&
			    heap_caps_get_dram_free_size() >= 0x800) {
				m = _heap_caps_malloc(0x14, 4, WDEV_FILE, 0x26f);
				if (m != NULL) {
					memcpy(m + 2, h, 0xc);
					MEMW();
					if ((h[0] & 0xc000) != 0)
						m[4] = (m[4] & 0xff00ffff) |
						       (((h[1] >> 8) & 0xffff) << 16);
					else
						m[4] = (m[4] & 0xfff0ffff) |
						       (((h[0] >> 16) & 0xfff) << 16);
					m[1] = (uint32_t)(uintptr_t)(m + 2);
					m[0] = typ;
					(void)pp_post(9, (uint32_t)(uintptr_t)m);
				}
			}
		}
		rx_desc_reset(d);
		d += 3;
		if (d >= (uint32_t *)(uintptr_t)ring_end)
			d = (uint32_t *)(uintptr_t)base;
		CTRLP(4) = d;
		goto after_ring;
	}

	for (;;) {
		h = *(uint32_t **)((uint8_t *)d + 4);
		chan = chm_get_current_channel();
		MEMW();
		MEMW();
		d[0] = d[0] & 0x7fffffff;
		wDev_Clear_hwrxdescbit(d);
		MEMW();
		MEMW();
		d[0] = d[0] & 0xe0ffffff;
		freq = (uint32_t)(int32_t)phy_get_bb_freqoffset();
		w = h[0];
		rate = *(uint8_t *)((uint8_t *)h + 0xc);
		c = *(uint8_t *)((uint8_t *)h + 8);
		drop = 0;
		special = 0;
		if (c != 0 && c != 0x32 && c != 0xf5)
			drop = 1;
		else {
			if ((w & 0x30000000) == 0) {
				if ((w & 0xc0000000) == 0) {
					drop = (g_ic[0x141] != 1);
					special = 0;
					if (rate == 0xd0 && g_ic[0x160] != 0)
						drop = 0;
				} else if ((rate & 0xf) != 0) {
					drop = ((rate & 0xf) != 8);
					special = 0;
				} else if (rate == 0x80) {
					drop = (d != (uint32_t *)(uintptr_t)hwhead);
					special = 1;
				} else if (rate < 0x81) {
					if (rate == 0x40 && g_ic[0xc] != 0) {
						drop = 0;
						special = 1;
					} else if (rate == 0x40) {
						drop = (wifi_sta_rx_probe_req == NULL);
						special = 1;
					} else {
						drop = 1;
						special = 1;
					}
				} else if (rate == 0xd0 || rate == 0xe0) {
					drop = 0;
					special = 1;
				} else {
					drop = 1;
					special = 1;
				}
			} else {
				if ((rate & 0xf) == 4) {
					drop = (((rate & 0xf0) - 0xa0) != 0);
					special = 0;
				} else if ((rate & 0xf) == 8) {
					drop = 0;
					special = 0;
				} else if ((rate & 0xf) == 0) {
					if ((rate & 0xf0) == 0x40) {
						drop = 0;
						special = 1;
						if (g_ic[0xc] == 0)
							drop = (wifi_sta_rx_probe_req == NULL);
					} else if ((rate & 0xf0) == 0x80) {
						intptr_t p;

						if ((w & 0x50000000) == 0x50000000) {
							h[0] = w & 0x7fffffff;
							p = (intptr_t)hwhead -
							    (intptr_t)d;
						} else {
							p = (intptr_t)
								(uintptr_t)
								(0x60000000u +
								 (w & 0xa0000000));
						}
						drop = (p != 0);
						special = 1;
					} else {
						drop = 0;
						special = 1;
					}
				} else {
					drop = 1;
					special = 0;
				}
			}
		}
		n = wDev_hwbuf_cnt();
		if (n >= 5 || special != 0)
			goto rx_deliver;
		if ((rate & 0xf) != 8)
			goto rx_drop;
		{
			uint32_t rflags, rrate, sublen;

			r = *(uint32_t **)((uint8_t *)CTRLP(4) + 4);
			sublen = 0x18;
			rflags = *(uint8_t *)((uint8_t *)r + 0xd) & 3;
			if (rflags == 3)
				sublen = 0x1e;
			rrate = *(uint8_t *)((uint8_t *)r + 0xc);
			if ((rrate & 0x8c) == 0x88)
				sublen += 2;
			len = hdr_len(h);
			if (rflags == 2 && sublen <= len) {
				uint8_t *sp = (uint8_t *)r + sublen + 0xc;

				if ((*(uint8_t *)((uint8_t *)r + 0xd) & 0x40) != 0) {
					sp += 4;
					if (((*(uint8_t *)(sp - 1) >> 5) & 1) != 0)
						sp += 4;
				}
				if (*(uint16_t *)(sp + 6) == 0x8e88)
					goto rx_deliver;
			}
		}
rx_drop:
		drop = 1;
rx_deliver:
		if ((*(uint8_t *)((uint8_t *)h + 0xd) & 3) == 2 &&
		    memcmp(g_ic + 0x199, (uint8_t *)h + 0x1c, 6) == 0)
			drop = 1;
		if ((h[0] & 0xc000) == 0)
			len = (((h[0] >> 16) & 0xfff) + 0xb) & 0xfffffffc;
		else
			len = (((h[1] >> 8) & 0xffff) + 0xb) & 0xfffffffc;
		if ((*(uint8_t *)((uint8_t *)h + 0xd) & 0x40) != 0)
			len -= 8;

		m = NULL;
		if (drop == 0) {
			uint32_t rem = len;
			uint32_t seg = *(uint32_t *)(g_wifi_menuconfig + 8);

			d2 = d;
			while (seg < rem) {
				MEMW();
				rem -= seg;
				if (((d2[0] >> 30) & 1) == 1) {
					drop = 1;
					break;
				}
				d2 += 3;
				if (d2 >= (uint32_t *)(uintptr_t)ring_end)
					d2 = (uint32_t *)(uintptr_t)base;
			}
			MEMW();
			if ((((d2[0] >> 30) & 1) == 0) || drop != 0) {
				drop = 1;
			} else {
				m = esf_rx_buf_alloc(7);
				if (m == NULL)
					drop = 1;
			}
		}
		if (drop == 0) {
			uint32_t count = 1;
			uint32_t rem = len;
			uint32_t seg = *(uint32_t *)(g_wifi_menuconfig + 8);

			MEMW();
			MEMW();
			MEMW();
			d[0] = (d[0] & 0xe0ffffff) |
			       (((((d[0] >> 24) & 0x1f) + 1) & 0x1f) << 24);
			d2 = d;
			while (seg < rem) {
				rem -= seg;
				MEMW();
				if ((d2[0] & 0x40000000) != 0)
					break;
				d2 += 3;
				if (d2 >= (uint32_t *)(uintptr_t)ring_end)
					d2 = (uint32_t *)(uintptr_t)base;
				MEMW();
				d2[0] = d2[0] & 0x7fffffff;
				wDev_Clear_hwrxdescbit(d2);
				MEMW();
				count++;
				MEMW();
				MEMW();
				MEMW();
				d2[0] = (d2[0] & 0xe0ffffff) |
					(((((d2[0] >> 24) & 0x1f) + 1) & 0x1f) << 24);
				seg = *(uint32_t *)(g_wifi_menuconfig + 8);
			}
			m[0] = (uint32_t)(uintptr_t)d;
			*(uint16_t *)((uint8_t *)m + 8) = (uint16_t)count;
			r = (uint32_t *)(uintptr_t)m[10];
			r[1] = ts + tsfoff;
			m[3] = (uint32_t)(uintptr_t)((uint8_t *)h + 0xc);
			m[4] = (uint32_t)(uintptr_t)h;
			h[2] = (h[2] & 0xfff0ffff) | ((chan & 0xf) << 16);
			*(uint8_t *)((uint8_t *)r + 3) = (uint8_t)chan;
			*(uint16_t *)((uint8_t *)m + 0x1c) = (uint16_t)freq;
			len = hdr_len(h);
			if (extradata < (uint8_t *)h + 0xc + len)
				memcpy(extradata, frontdata,
				       (uint8_t *)h + 0xc + len - extradata);
			lmacRxDone(m);
		}

		/* Refill from the frame's first descriptor to the HW head. */
		{
			if ((d[0] & 0x40000000) == 0) {
				if (((d[0] >> 24) & 0x1f) == 0)
					rx_desc_reset(d);
				if (d == (uint32_t *)(uintptr_t)hwhead)
					goto ring_head_done;
				d += 3;
				if (d >= (uint32_t *)(uintptr_t)ring_end)
					d = (uint32_t *)(uintptr_t)base;
				for (;;) {
					if ((d[0] & 0x40000000) == 0) {
						if (((d[0] >> 24) & 0x1f) == 0)
							rx_desc_reset(d);
						if (d == (uint32_t *)(uintptr_t)hwhead)
							goto ring_head_done;
						d += 3;
						if (d >= (uint32_t *)(uintptr_t)ring_end)
							d = (uint32_t *)(uintptr_t)base;
						continue;
					}
					if (((d[0] >> 24) & 0x1f) == 0)
						rx_desc_reset(d);
					goto ring_head_done;
				}
			} else {
				if (((d[0] >> 24) & 0x1f) == 0)
					rx_desc_reset(d);
			}
ring_head_done:
			if (d == (uint32_t *)(uintptr_t)hwhead) {
				d += 3;
				if (d >= (uint32_t *)(uintptr_t)ring_end)
					d = (uint32_t *)(uintptr_t)base;
				CTRLP(4) = d;
				wDev_Check_And_Move_hwbuf();
				goto after_ring;
			}
			d += 3;
			if (d >= (uint32_t *)(uintptr_t)ring_end)
				d = (uint32_t *)(uintptr_t)base;
			CTRLP(4) = d;
			break;
		}
	}

after_ring:
	if ((status & 0x20000000) != 0)
		pp_post(0xc, 0);
	if ((status & 0x100000) != 0)
		WDEV_ASSERT(0x679);
	if ((status & 0x10000000) != 0)
		WDEV_ASSERT(0x67e);

fiq_exit:
	do {
		MEMW();
		REG32(0x3ff00000) = 0;
		MEMW();
	} while (REG32(0x3ff00000) != 0);
	NMIIrqIsOn--;
	if (CTRL8(0) != 0) {
		MEMW();
		REG32(WDEV_INT_CLEAR) = status;
	}
	MEMW();
	REG32(WDEV_INT_STATUS) = saved;
	(void)i;
	(void)tx;
	(void)tsfoff;
	(void)freq;
	(void)w;
	(void)mode;
}

/* Diagnostic register dump (wdev_dbg_reg).  The blob prints 32
 * registers with its own log-prefixed format strings; the addresses
 * and order are from the B42 decompile (0x40113684..0x40113a1d). */
static const struct {
	const char *fmt;
	uint32_t reg;
} wdev_dbg_tab[] = {
	{ "\033[0;32mI (%d) %s:NOW: %x\n\033[0m", 0x3ff20c00 },
	{ "\033[0;32mI (%d) %s:WDEVRX_CCK_ERRCNT: %x\n\033[0m", 0x3ff2017c },
	{ "\033[0;32mI (%d) %s:WDEVRX_OFDM_ERRCNT: %x\n\033[0m", 0x3ff20180 },
	{ "\033[0;32mI (%d) %s:WDEVRX_AGC_ERRCNT: %x\n\033[0m", 0x3ff20184 },
	{ "\033[0;32mI (%d) %s:WDEVRX_SF_CNT: %x\n\033[0m", 0x3ff20188 },
	{ "\033[0;32mI (%d) %s:WDEVRX_ABORT_CNT: %x\n\033[0m", 0x3ff2018c },
	{ "\033[0;32mI (%d) %s:WDEVRX_FCS_ERRCNT: %x\n\033[0m", 0x3ff20190 },
	{ "\033[0;32mI (%d) %s:WDEVRX_FIFO_OVFCNT: %x\n\033[0m", 0x3ff20194 },
	{ "\033[0;32mI (%d) %s:WDEVRX_APENTRYBUF_FULLCNT: %x\n\033[0m",
	  0x3ff20198 },
	{ "\033[0;32mI (%d) %s:WDEVRX_BUF_FULLCNT: %x\n\033[0m", 0x3ff2019c },
	{ "\033[0;32mI (%d) %s:WDEVRX_OTHER_UNICASTCNT: %x\n\033[0m",
	  0x3ff201a0 },
	{ "\033[0;32mI (%d) %s:WDEVRX_TKIP_ERRCNT: %x\n\033[0m", 0x3ff201a4 },
	{ "\033[0;32mI (%d) %s:WDEVRX_SAMEBM_ERRCNT: %x\n\033[0m", 0x3ff201a8 },
	{ "\033[0;32mI (%d) %s:WDEVRXACK_INT_CNT: %x\n\033[0m", 0x3ff201ac },
	{ "\033[0;32mI (%d) %s:WDEVRXRTS_INT_CNT: %x\n\033[0m", 0x3ff201b0 },
	{ "\033[0;32mI (%d) %s:WDEVRXCTS_INT_CNT: %x\n\033[0m", 0x3ff201b4 },
	{ "\033[0;32mI (%d) %s:WDEVRXRIFS_INT_CNT: %x\n\033[0m", 0x3ff201b8 },
	{ "\033[0;32mI (%d) %s:WDEVRX_DATASUC_CNT: %x\n\033[0m", 0x3ff201b4 },
	{ "\033[0;32mI (%d) %s:WDEVRX_END_CNT: %x\n\033[0m", 0x3ff201bc },
	{ "\033[0;32mI (%d) %s:WDEVDIAG0: %x\n\033[0m", 0x3ff201c0 },
	{ "\033[0;32mI (%d) %s:WDEVDIAG1: %x\n\033[0m", 0x3ff20e2c },
	{ "\033[0;32mI (%d) %s:WDEVDIAG2: %x\n\033[0m", 0x3ff20e30 },
	{ "\033[0;32mI (%d) %s:WDEVDIAG3: %x\n\033[0m", 0x3ff20e34 },
	{ "\033[0;32mI (%d) %s:WDEVDIAG4: %x\n\033[0m", 0x3ff20e38 },
	{ "\033[0;32mI (%d) %s:WDEVDIAG5: %x\n\033[0m", 0x3ff201cc },
	{ "\033[0;32mI (%d) %s:WDEVDIAG6: %x\n\033[0m", 0x3ff201d0 },
	{ "\033[0;32mI (%d) %s:WDEVDIAG7: %x\n\033[0m", 0x3ff201d4 },
	{ "\033[0;32mI (%d) %s:WDEVDIAG8: %x\n\033[0m", 0x3ff201d8 },
	{ "\033[0;32mI (%d) %s:WDEVDIAG9: %x\n\033[0m", 0x3ff20410 },
	{ "\033[0;32mI (%d) %s:WDEVDIAG10: %x\n\033[0m", 0x3ff20414 },
	{ "\033[0;32mI (%d) %s:WDEVDIAG11: %x\n\033[0m", 0x3ff20418 },
	{ "\033[0;32mI (%d) %s:WDEVDIAG11: %x\n\033[0m", 0x3ff20e3c },
};

void
wdev_dbg_reg(void)
{
	unsigned i;

	for (i = 0; i < sizeof(wdev_dbg_tab) / sizeof(wdev_dbg_tab[0]); i++) {
		uint32_t ts = esp_log_early_timestamp();

		MEMW();
		ets_printf(wdev_dbg_tab[i].fmt, ts, "wifi",
			   REG32(wdev_dbg_tab[i].reg));
	}
}
