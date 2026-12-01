/*
 * test_wdev.c - Host tests for the clean-room wdev.c.
 *
 * Build:
 *   cc -m32 -std=c99 -Wall -Wextra -Werror -DWDEV_HOST_TEST -I. \
 *      -o /tmp/test_wdev wdev.c test/test_wdev.c
 *
 * Expected values are hand-computed from the disassembly and the
 * linked-image cross-check recorded in re/B42-WDEV.md.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "wdev.h"

/* ---- fake register file: 0x3ff20000 .. 0x3ff21fff -------------- */
static uint32_t regs[0x2000 / 4];

uint32_t *
wdev_host_reg(uint32_t addr)
{
	return &regs[(addr & 0x1fff) >> 2];
}

#define R(a)	(*wdev_host_reg((uint32_t)(a)))

static int fails;
#define CHECK(c) do { if (!(c)) { \
	printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

/* ---- blob globals ----------------------------------------------- */
uint8_t g_ic[0x1000];
uint8_t g_wifi_menuconfig[0x40];
const uint8_t ieee80211_ethbroadcast[6] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
void *wifi_sta_rx_probe_req;

/* ---- stubs ------------------------------------------------------- */
static int n_chain;
static uint32_t chain_args[8][8];

void
lldesc_build_chain(void *desc, uint32_t desc_size, void *buf,
		   uint32_t buf_len, uint32_t buf_size, uint32_t flag,
		   void *out0, void *out1)
{
	uint32_t *d = desc;
	uint32_t n = desc_size / 12;
	uint32_t i;

	if (n_chain < 8) {
		chain_args[n_chain][0] = (uint32_t)(uintptr_t)desc;
		chain_args[n_chain][1] = desc_size;
		chain_args[n_chain][2] = (uint32_t)(uintptr_t)buf;
		chain_args[n_chain][3] = buf_len;
		chain_args[n_chain][4] = buf_size;
		chain_args[n_chain][5] = flag;
		chain_args[n_chain][6] = (uint32_t)(uintptr_t)out0;
		chain_args[n_chain][7] = (uint32_t)(uintptr_t)out1;
	}
	n_chain++;
	for (i = 0; i < n && i < 64; i++) {
		d[i * 3 + 0] = (buf_size & 0xfff) | ((buf_size & 0xfff) << 12);
		d[i * 3 + 1] = (uint32_t)(uintptr_t)buf + i * buf_size;
		d[i * 3 + 2] = (uint32_t)(uintptr_t)&d[((i + 1) % n) * 3];
	}
	if (out0 != NULL)
		*(void **)out0 = d;
	if (out1 != NULL)
		((uint32_t *)out1)[0] = (uint32_t)(uintptr_t)&d[(n - 1) * 3];
}

static int n_alloc, n_zalloc, n_free;
static void *last_free;

void *
_heap_caps_malloc(uint32_t size, uint32_t caps, const char *file, int line)
{
	(void)caps; (void)file; (void)line;
	n_alloc++;
	return malloc(size);
}

void *
_heap_caps_zalloc(uint32_t size, uint32_t caps, const char *file, int line)
{
	(void)caps; (void)file; (void)line;
	n_zalloc++;
	return calloc(1, size);
}

void
_heap_caps_free(void *p, const char *file, int line)
{
	(void)file; (void)line;
	n_free++;
	last_free = p;
	free(p);
}

uint32_t
heap_caps_get_dram_free_size(void)
{
	return 0x2000;
}

/* esf pool: one RX buffer */
static uint32_t esf[17];
static uint8_t rxhdr[16];
static int n_esf;

void *
esf_rx_buf_alloc(int type)
{
	if (type != 7)
		return NULL;
	n_esf++;
	memset(esf, 0, sizeof(esf));
	esf[10] = (uint32_t)(uintptr_t)rxhdr;
	return esf;
}

static int n_post, last_post_type;
static uint32_t last_post_arg;

int32_t
pp_post(uint32_t type, uint32_t arg)
{
	n_post++;
	last_post_type = (int)type;
	last_post_arg = arg;
	return 1;
}

static int n_rxdone, n_status, n_succ, n_rts, n_cts, n_ack, n_txerr;
static void *last_rxdone;
static uint32_t last_status_ac, last_status_res, last_succ_ac, last_succ_arg;

void
lmacRxDone(void *node) { n_rxdone++; last_rxdone = node; }
void
lmac_set_status(uint32_t ac, uint32_t st)
{ n_status++; last_status_ac = ac; last_status_res = st; }
void
lmacProcessTxSuccess(uint32_t ac, uint8_t arg)
{ n_succ++; last_succ_ac = ac; last_succ_arg = arg; }
void lmacProcessTxRtsError(uint32_t c, uint32_t a) { (void)c; (void)a; n_rts++; }
void lmacProcessCtsTimeout(uint32_t a) { (void)a; n_cts++; }
void lmacProcessAckTimeout(uint32_t a) { (void)a; n_ack++; }
void lmacProcessTxError(uint32_t c, uint32_t a) { (void)c; (void)a; n_txerr++; }

uint32_t chm_get_current_channel(void) { return 6; }
int16_t phy_get_bb_freqoffset(void) { return -5; }
uint32_t esp_log_early_timestamp(void) { return 7; }
void esp_log_write(int l, const char *t, const char *f, ...)
{ (void)l; (void)t; (void)f; }
int ets_printf(const char *f, ...) { (void)f; return 0; }
void ets_delay_us(uint32_t us) { (void)us; }
void vPortETSIntrLock(void) { }
void vPortETSIntrUnlock(void) { }

/* ---- helpers ----------------------------------------------------- */
static void
reset_all(void)
{
	memset(regs, 0, sizeof(regs));
	memset(g_ic, 0, sizeof(g_ic));
	memset(g_wifi_menuconfig, 0, sizeof(g_wifi_menuconfig));
	g_ic[0x141] = 1;
	g_wifi_menuconfig[1] = 6;	/* tx descs */
	g_wifi_menuconfig[2] = 7;	/* rx descs */
	g_wifi_menuconfig[0x11] = 4;
	*(uint32_t *)(g_wifi_menuconfig + 4) = 0x40;
	*(uint32_t *)(g_wifi_menuconfig + 8) = 0x200;
	*(uint32_t *)(g_wifi_menuconfig + 0xc) = 0x40;
	n_chain = n_alloc = n_zalloc = n_free = 0;
	n_post = last_post_type = n_esf = 0;
	n_rxdone = n_status = n_succ = n_rts = n_cts = n_ack = n_txerr = 0;
	last_rxdone = NULL;
}

int
main(void)
{
	uint8_t mac[6] = { 1, 2, 3, 4, 5, 6 };
	uint8_t mac2[6] = { 0x10, 0x20, 0x30, 0x40, 0x50, 0x60 };
	uint32_t v;

	/* --- Option_Init register equations --- */
	reset_all();
	R(0x3ff20c68) = 0x00110000;
	R(0x3ff20e08) = 0xffffffff;
	wDev_Option_Init();
	CHECK(R(0x3ff20c88) == 0x8084a000);
	CHECK(R(0x3ff20c90) == 8);
	CHECK(R(0x3ff20c94) == 3);
	CHECK(R(0x3ff20e08) == 0xffffff0f);
	CHECK(R(0x3ff20c68) == 0x00230000);
	CHECK(R(0x3ff20c6c) == 0x1616);
	CHECK(R(0x3ff20c14) == 0xc00000f0);

	/* --- EnableTransmit: per-AC window and 10-bit backoff --- */
	reset_all();
	wDev_EnableTransmit(3, 7, 0x12345678);
	CHECK(R(0x3ff20dc0 - 3 * 0x18) == ((0x278u) << 12));
	CHECK(R(0x3ff20dc4 - 3 * 0x18) == 0xc0000000u);

	/* --- MAC / BSSID / RX policy --- */
	reset_all();
	wDev_SetMacAddress(0, mac);
	CHECK(R(0x3ff20c48) == 0x04030201);
	CHECK(R(0x3ff20c4c) == 0x00000605);
	CHECK(R(0x3ff20c58) == 0xffffffff);
	CHECK(R(0x3ff20c5c) == 0x0001ffff);
	wDev_SetMacAddress(1, mac2);
	CHECK(R(0x3ff20c50) == 0x40302010);
	CHECK(R(0x3ff20c54) == 0x00006050);
	CHECK(R(0x3ff20c60) == 0xffffffff);
	CHECK(R(0x3ff20c64) == 0x0001ffff);

	reset_all();
	R(0x3ff20c3c) = 0xffffffff;
	wDev_SetBssid(0, mac);
	CHECK(R(0x3ff20c28) == 0x04030201);
	CHECK(R(0x3ff20c2c) == 0x0605);
	CHECK(R(0x3ff20c38) == 0xffffffff);
	CHECK(R(0x3ff20c3c) == 0x0001ffff);

	reset_all();
	R(0x3ff20c3c) = 0xffffffff;
	R(0x3ff20c44) = 0xffffffff;
	wDev_SetRxPolicy(0, 0, NULL);
	CHECK(R(0x3ff20c3c) == 0xfffeffff);
	wDev_SetRxPolicy(0, 1, NULL);
	CHECK(R(0x3ff20c44) == 0xfffeffff);
	wDev_SetRxPolicy(2, 0, mac);
	CHECK(R(0x3ff20c28) == 0x04030201);

	/* --- key table --- */
	reset_all();
	wDev_Insert_KeyEntry(2, 1, 3, mac, 4, "\xa1\xa2\xa3\xa4\xa5", 5);
	CHECK(R(0x3ff21400 + 4 * 0x28) == 0x04030201);
	v = R(0x3ff21400 + 4 * 0x28 + 4);
	CHECK(v == (0x0605 | (1u << 24) | (3u << 30) |
		    (2u << 18) | (6u << 21)));
	CHECK(R(0x3ff2080c) == (1u << 4));
	CHECK(*(uint8_t *)wdev_host_reg(0x3ff21400 + 4 * 0x28 + 8) == 0xa1);
	{
		uint32_t alg, keyid;
		uint8_t b24, m[6], key[5];

		memset(key, 0, sizeof(key));
		wDev_Get_KeyEntry(&alg, &b24, &keyid, m, 4, key, 5);
		CHECK(alg == 2 && keyid == 3 && b24 == 1);
		CHECK(memcmp(m, mac, 6) == 0);
		CHECK(memcmp(key, "\xa1\xa2\xa3\xa4\xa5", 5) == 0);
	}
	/* alg 5 remaps to 1 with the extra bit and slot type 7 */
	wDev_Insert_KeyEntry(5, 0, 0, mac, 5, "x", 1);
	v = R(0x3ff21400 + 5 * 0x28 + 4);
	CHECK(((v >> 18) & 7) == 1);
	CHECK(((v >> 16) & 3) == 1);
	CHECK(((v >> 21) & 7) == 7);
	{
		uint32_t alg, keyid;
		uint8_t b24, m[6];

		wDev_Get_KeyEntry(&alg, &b24, &keyid, m, 5, m, 0);
		CHECK(alg == 5);
	}
	wDev_remove_KeyEntry(4);
	CHECK(R(0x3ff21400 + 4 * 0x28) == 0);
	CHECK((R(0x3ff2080c) & (1u << 4)) == 0);

	/* --- crypto --- */
	reset_all();
	wDev_Crypto_Conf(0, 1, 0);
	CHECK(R(0x3ff20800) == (0x00010303u | 0x10000000u));
	wDev_Crypto_Conf(1, 3, 1);
	CHECK(R(0x3ff20804) == (0x00010303u | 0x00020000u));
	wDev_Crypto_Disable(0);
	CHECK(R(0x3ff20800) == 0x00030000);

	/* --- RXBA --- */
	reset_all();
	wDev_AddRXBA(2, mac, 5, 0xabc, 0x40);
	CHECK(R(0x3ff20154 - 2 * 0x18) == 0x04030201);
	CHECK(R(0x3ff20150 - 2 * 0x18) == 0x0605);
	CHECK(R(0x3ff20158 - 2 * 0x18) == ((0x40u << 13) | 0xabc));
	CHECK(R(0x3ff2014c - 2 * 0x18) == ((5u << 12) | 0xc0000005));
	wDev_RemoveRXBA(2);
	CHECK(R(0x3ff20154 - 2 * 0x18) == 0);

	/* --- promiscuous filters and lengths --- */
	reset_all();
	wDev_set_promiscuous_filter((const uint8_t *)"\x01\x02\x03\x04");
	{
		uint8_t f[4];

		wDev_get_promiscuous_filter(f);
		CHECK(f[0] == 1 && f[1] == 2 && f[2] == 3 && f[3] == 4);
	}
	wDev_set_promiscuous_ctrl_filter((const uint8_t *)"\x05\x06\x07\x08");
	{
		uint8_t f[4];

		wDev_get_promiscuous_ctrl_filter(f);
		CHECK(f[0] == 5 && f[1] == 6 && f[2] == 7 && f[3] == 8);
	}
	esp_wifi_set_promiscuous_data_len(0x700);
	esp_wifi_get_promiscuous_data_len(&v);
	CHECK(v == 0x5dc);
	esp_wifi_set_promiscuous_len_filter(10, 2000);
	{
		uint32_t a, b;

		esp_wifi_get_promiscuous_len_filter(&a, &b);
		CHECK(a == 10 && b == 10);	/* blob reads min twice */
	}
	CHECK(esp_wifi_set_recv_data_frame_payload(1) == 0);
	{
		uint8_t on = 0;

		CHECK(esp_wifi_get_recv_data_frame_payload(&on) == 0 && on == 1);
	}

	/* --- beacon / TBTT --- */
	reset_all();
	wDev_Set_Beacon_Int(0x19000);
	wDev_Reset_TBTT();
	CHECK(R(0x3ff2105c) == 0 && R(0x3ff21060) == 0);
	R(0x3ff21048) = 0x18000;
	wDev_Get_Next_TBTT();

	/* --- MacTim --- */
	reset_all();
	R(0x3ff21004) = 0x1000;
	R(0x3ff21008) = 7;
	wDev_MacTimArm(0x100);
	CHECK(R(0x3ff2109c) == 0x1100);
	CHECK(R(0x3ff210a0) == 7);
	CHECK(R(0x3ff21098) == 0x80000000);
	R(0x3ff21004) = 0xfffffff0;
	R(0x3ff21008) = 7;
	wDev_MacTimArm(0x20);
	CHECK(R(0x3ff2109c) == 0x10);
	CHECK(R(0x3ff210a0) == 8);

	wDev_MacTimSetFunc(0x1234);
	CHECK(R(0x3ff21014) == 0x80000000);
	wDev_MacTim1SetFunc(0x5678);
	CHECK(R(0x3ff21058) == 0x80000000);
	R(0x3ff21048) = 0x100;
	R(0x3ff2104c) = 3;
	wDev_MacTim1Arm(0x10);
	CHECK(R(0x3ff210cc) == 0x110 && R(0x3ff210d0) == 3);

	/* --- ForceAck6M --- */
	reset_all();
	wDevForceAck6M(0);
	CHECK(R(0x3ff2040c) == 0x70c07);
	wDevForceAck6M(1);
	CHECK(R(0x3ff2040c) == 0x70b00);

	/* --- initialisation: rings, descriptor bits, TX chain --- */
	reset_all();
	wDev_Initialize();
	CHECK(n_chain == 3);
	CHECK(chain_args[0][1] == 7 * 12);	/* RX desc stride */
	CHECK(chain_args[0][3] == 7 * 0x200);	/* RX buffer span */
	CHECK(chain_args[0][4] == 0x200);
	CHECK(chain_args[0][5] == 1);
	CHECK(chain_args[1][1] == 4 * 12);	/* cfg[0x11] block */
	CHECK(chain_args[1][3] == 4 * 4);
	CHECK(chain_args[1][5] == 0);
	CHECK(chain_args[2][1] == 6 * 12);	/* TX desc stride */
	CHECK(chain_args[2][3] == 6 * 0x40);
	CHECK(chain_args[2][5] == 1);
	CHECK(R(0x3ff20080) == chain_args[0][0]);
	CHECK(R(0x3ff20088) == chain_args[2][0]);
	CHECK(*(void **)(wDevCtrl + 0x18) != NULL);
	CHECK(*(void **)(wDevCtrl + 0x1c) != NULL);
	CHECK(*(void **)(wDevCtrl + 0x0c) == (void *)(wDevCtrl + 0x14));
	CHECK(R(0x3ff20008) == (uint32_t)(uintptr_t)*(void **)(wDevCtrl + 4));
	CHECK(R(0x3ff20178) == 2);

	/* --- descriptor helpers --- */
	{
		uint8_t *base = *(uint8_t **)(wDevCtrl + 4);
		uint8_t *d1 = base + 12;

		CHECK(RxNodeNum() == 7);
		wDev_Clear_hwrxdescbit(d1);
		/* The blob's bit-fold is not an exact popcount: 0x7d
		 * also folds to 7 (B42, RxNodeNum). */
		CHECK(RxNodeNum() == 7);
		wDev_Set_hwrxdescbit(d1);
		CHECK(RxNodeNum() == 7);
		CHECK(wDev_hwbuf_cnt() == 14);
	}

	/* --- ProcessFiq: TX completion dispatch --- */
	reset_all();
	v = (2u << 8) | (0u << 28);
	R(0x3ff20c84) = v;
	R(0x3ff20e04) = (0x42u << 16) | 0x1000000u;
	R(0x3ff20c20) = 0x00080000;
	wDev_ProcessFiq();
	CHECK(n_status == 1 && last_status_ac == 2 && last_status_res == 0);
	CHECK(n_succ == 1 && last_succ_ac == 2 && last_succ_arg == 0x42);

	/* --- ProcessFiq: RX ring delivery --- */
	reset_all();
	wDev_Initialize();
	{
		uint8_t *base = *(uint8_t **)(wDevCtrl + 4);
		uint32_t *d = (uint32_t *)(void *)base;
		uint8_t *h = base + 7 * 12;	/* frontdata */

		memset(h, 0, 0x40);
		h[8] = 0;		/* accept */
		h[0xc] = 0;		/* 1 Mbps */
		*(uint32_t *)h = (40u << 16);	/* len 40, no ampdu */
		d[0] = 0x80000000u | 0x40000000u | (0x200 & 0xfff) |
		       ((0x200 & 0xfff) << 12);
		d[1] = (uint32_t)(uintptr_t)h;
		R(0x3ff20014) = (uint32_t)(uintptr_t)d;
		R(0x3ff20c20) = 0x100;
		wDev_ProcessFiq();
		CHECK(n_rxdone == 1);
		CHECK(last_rxdone == (void *)esf);
		CHECK(esf[0] == (uint32_t)(uintptr_t)d);
		CHECK(esf[3] == (uint32_t)(uintptr_t)(h + 0xc));
		CHECK(esf[4] == (uint32_t)(uintptr_t)h);
		CHECK(*(uint16_t *)((uint8_t *)esf + 8) == 1);
		CHECK(*(uint8_t *)((uint8_t *)(uintptr_t)esf[10] + 3) == 6);
		CHECK((*(uint32_t *)(h + 8) & 0xf0000) == (6u << 16));
		CHECK(((d[0] >> 24) & 0x1f) == 1);	/* held for recycle */
	}

	/* --- ProcessFiq: multi-descriptor frame --- */
	reset_all();
	wDev_Initialize();
	{
		uint8_t *base = *(uint8_t **)(wDevCtrl + 4);
		uint32_t *d = (uint32_t *)(void *)base;
		uint8_t *h = base + 7 * 12;

		memset(h, 0, 0x40);
		h[8] = 0;
		h[0xc] = 0;
		*(uint32_t *)h = (0x300u << 16);	/* two 0x200 segments */
		d[0] = 0x80000000u | 0x200 | (0x200 << 12);
		d[1] = (uint32_t)(uintptr_t)h;
		d[3] = 0x80000000u | 0x40000000u | 0x200 | (0x200 << 12);
		d[4] = (uint32_t)(uintptr_t)(h + 0x200);
		R(0x3ff20014) = (uint32_t)(uintptr_t)d;
		R(0x3ff20c20) = 0x100;
		wDev_ProcessFiq();
		CHECK(n_rxdone == 1);
		CHECK(*(uint16_t *)((uint8_t *)esf + 8) == 2);
		CHECK(((d[0] >> 24) & 0x1f) == 1);
		CHECK(((d[3] >> 24) & 0x1f) == 1);
	}

	/* --- ProcessFiq: RX drop path (unknown class) --- */
	reset_all();
	wDev_Initialize();
	{
		uint8_t *base = *(uint8_t **)(wDevCtrl + 4);
		uint32_t *d = (uint32_t *)(void *)base;
		uint8_t *h = base + 7 * 12;

		memset(h, 0, 0x40);
		h[8] = 0x11;		/* unknown class: drop */
		*(uint32_t *)h = (40u << 16);
		d[0] = 0x80000000u | 0x40000000u | 0x200 | (0x200 << 12);
		d[1] = (uint32_t)(uintptr_t)h;
		R(0x3ff20014) = (uint32_t)(uintptr_t)d;
		R(0x3ff20c20) = 0x100;
		wDev_ProcessFiq();
		CHECK(n_rxdone == 0);
		CHECK(n_esf == 0);
		CHECK((d[0] & 0x80000000u) != 0);
	}

	/* --- sniffer go/exit register sequence --- */
	reset_all();
	wdev_go_sniffer();
	CHECK(wDevCtrl[0] == 1);
	CHECK(R(0x3ff20c94) == 0);
	CHECK(R(0x3ff20800) == 0x03000000);
	CHECK(R(0x3ff20804) == 0x03000000);
	CHECK(WDEV_INTEREST_EVENT == (0x2c8803u | 0xc));
	CHECK(R(0x3ff20c18) == (0x2c8803u | 0xc));
	CHECK(R(0x3ff20c94) == 0);	/* bit0 cleared at the end */
	CHECK(R(0x60009d44) == 0);
	wdev_exit_sniffer();
	CHECK(wDevCtrl[0] == 0);
	CHECK(R(0x3ff20c94) == 1);
	CHECK(R(0x3ff20800) == 0x00010000);
	CHECK(R(0x3ff20804) == 0x00010000);
	CHECK((WDEV_INTEREST_EVENT & 0xc) == 0);
	CHECK(R(0x3ff20c5c) == 0x1ffff);

	/* --- sniffer address / unicast disable --- */
	reset_all();
	wdev_set_sniffer_addr(mac);
	CHECK((R(0x3ff2006c) & 7) == 7);
	CHECK(R(0x3ff20c48) == 0x04030201);
	wdev_disable_unicast_pkt();
	CHECK(R(0x3ff20c5c) == 0x1ffff);
	CHECK(R(0x3ff20c38) == 0x1ffff);

	if (fails == 0)
		printf("WDEV: ALL PASS\n");
	return fails != 0;
}
