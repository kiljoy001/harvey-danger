/*
 * test_net80211_small.c - Host tests for the first libnet80211 leaf
 * objects: ieee80211_ets, ieee80211_phy, ieee80211_rfid,
 * ieee80211_ie_vendor.
 *
 * Build (from firmware/lib80211):
 *   cc -std=c99 -Wall -Wextra -Werror -I. -DNET80211_HOST_TEST \
 *      -o /tmp/test_n11 ieee80211_ets.c ieee80211_phy.c \
 *      ieee80211_rfid.c ieee80211_ie_vendor.c test/test_net80211_small.c
 *   /tmp/test_n11
 *
 * Expected bytes are hand-computed from re/inventory/b43/.
 */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>

#include "net80211.h"

static int fails;
#define CHECK(c) do { if (!(c)) { \
	printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

/* ---- host state -------------------------------------------------- */
uint8_t g_ic[0x1b0];
uint8_t nvs[8];
uint8_t *g_wifi_nvs = nvs;

static uint32_t reg_mmio[4];
uint32_t *
net80211_host_reg(uint32_t addr)
{
	(void)addr;
	return &reg_mmio[0];
}

static int lock_depth, n_lock;
void vPortETSIntrLock(void) { lock_depth++; n_lock++; }
void vPortETSIntrUnlock(void) { lock_depth--; }

/* ---- esf_buf_alloc stub ------------------------------------------ */
static uint32_t fake_esf[17];
static int n_alloc;
static uint32_t alloc_type;
static void *alloc_data;
static uint32_t alloc_len;
static int alloc_fail;

void *
esf_buf_alloc(void *data, uint32_t type, uint32_t len)
{
	n_alloc++;
	alloc_type = type;
	alloc_data = data;
	alloc_len = len;
	if (alloc_fail)
		return NULL;
	fake_esf[3] = 0x00001000;
	return fake_esf;
}

static void
reset_all(void)
{
	memset(g_ic, 0, sizeof(g_ic));
	memset(nvs, 0, sizeof(nvs));
	memset(reg_mmio, 0, sizeof(reg_mmio));
	n_lock = 0;
	lock_depth = 0;
	n_alloc = 0;
	alloc_fail = 0;
	fails = 0;
}

/* ---- tests ------------------------------------------------------- */
static void
test_vendor(void)
{
	uint8_t b[64], data[8] = { 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff, 0x11, 0x22 };
	uint8_t mac3[3] = { 1, 2, 3 };
	uint8_t *r;

	reset_all();
	r = ieee80211_add_ie_vendor_esp_head(b, 7, 8, 0x20);
	CHECK(r == b + 7);
	CHECK(b[0] == 0xdd && b[1] == 0x20);
	CHECK(b[2] == 0x18 && b[3] == 0xfe && b[4] == 0x34);
	CHECK(b[5] == 7 && b[6] == 8);

	memset(b, 0, sizeof(b));
	r = ieee80211_add_ie_vendor_esp_freq_annon(b, 6, 7, 0x1234);
	CHECK(r == b + 11);
	{
		static const uint8_t want[11] = {
			0xdd, 9, 0x18, 0xfe, 0x34, 3, 1, 6, 7, 0x34, 0x12
		};

		CHECK(memcmp(b, want, 11) == 0);
	}

	memset(b, 0, sizeof(b));
	ieee80211_add_ie_vendor_esp_simple_pair(b, 1, 2, 3, 4, data, 5);
	CHECK(b[0] == 0xdd && b[1] == 14);
	CHECK(memcmp(b + 2, "\x18\xfe\x34\x05\x01", 5) == 0);
	CHECK(b[7] == 1 && b[8] == 2 && b[9] == 3 && b[10] == 4);
	CHECK(memcmp(b + 11, data, 5) == 0);

	memset(b, 0, sizeof(b));
	r = ieee80211_add_ie_vendor_esp_now(b, data, 5);
	CHECK(r == b + 12);
	CHECK(b[0] == 0xdd && b[1] == 10);
	CHECK(memcmp(b + 2, "\x18\xfe\x34\x04\x01", 5) == 0);
	CHECK(memcmp(b + 7, data, 5) == 0);

	memset(b, 0, sizeof(b));
	r = ieee80211_add_ie_vendor_esp_ssid(b, "abc", 3);
	CHECK(r == b + 12);
	CHECK(b[0] == 0xdd && b[1] == 10);
	CHECK(memcmp(b + 2, "\x18\xfe\x34\x06\x01", 5) == 0);
	CHECK(b[7] == 0 && b[8] == 3);
	CHECK(memcmp(b + 9, "abc", 3) == 0);

	memset(b, 0, sizeof(b));
	r = ieee80211_add_ie_vendor_esp_manufacturer(b, mac3, data, 4);
	CHECK(r == b + 14);
	CHECK(b[0] == 0xdd && b[1] == 12);
	CHECK(memcmp(b + 2, "\x18\xfe\x34\xdd\x01", 5) == 0);
	CHECK(b[7] == 1 && b[8] == 2 && b[9] == 3);
	CHECK(memcmp(b + 10, data, 4) == 0);
}

static void
test_ets(void)
{
	int frm = 0;

	reset_all();
	ieee80211_getmgtframe(&frm, 2, 10);
	CHECK(n_alloc == 1 && alloc_type == 5 && alloc_len == 12 &&
	      alloc_data == NULL);
	CHECK(frm == 0x1002);

	reset_all();
	ieee80211_getmgtframe(&frm, 0, 0x40);
	CHECK(alloc_type == 5 && alloc_len == 0x40 && frm == 0x1000);

	reset_all();
	ieee80211_getmgtframe(&frm, 0, 0x41);
	CHECK(alloc_type == 4 && alloc_len == 0x44);

	reset_all();
	alloc_fail = 1;
	frm = 0x7777;
	ieee80211_getmgtframe(&frm, 4, 4);
	CHECK(frm == 0x7777);	/* untouched on allocation failure */
}

static void
test_phy(void)
{
	uint8_t node[0x20];

	reset_all();
	memset(node, 0, sizeof(node));
	ieee80211_phy_init(1);
	CHECK(g_ic[0x14] == 4);
	CHECK(memcmp(g_ic + 0x15, "\x8b\x96\x82\x84", 4) == 0);
	CHECK(g_ic[0x163] == 0 && g_ic[0x164] == 3);
	CHECK(g_ic[0x64] == 3 && g_ic[0x65] == 0 &&
	      g_ic[0x66] == 0 && g_ic[0x67] == 4);

	reset_all();
	ieee80211_phy_init(3);
	CHECK(g_ic[0x14] == 12);
	CHECK(memcmp(g_ic + 0x15,
		     "\x8b\x96\x82\x84\x0c\x18\x30\x60\x6c\x12\x24\x48",
		     12) == 0);
	CHECK(g_ic[0x164] == 0x0b && g_ic[0x64] == 0x0c);

	reset_all();
	node[0x0c] = 1;
	CHECK(ieee80211_phy_type_get(g_ic, node) == 0);
	node[0x0c] = 2;
	CHECK(ieee80211_phy_type_get(g_ic, node) == 1);
	node[0x0c] = 3;
	CHECK(ieee80211_phy_type_get(g_ic, node) == 2);
	*(uint32_t *)(g_ic + 0x84) = 0x8000;
	CHECK(ieee80211_phy_type_get(g_ic, node) == 3);
}

static void *last_cb_arg;
static int n_cb;
static void
rfid_cb(void *arg)
{
	n_cb++;
	last_cb_arg = arg;
}

static void
test_rfid(void)
{
	uint8_t frame[32];

	reset_all();
	nvs[0] = 1;
	CHECK(ieee80211_rfid_locp_recv_open() == -1);
	CHECK(reg_mmio[0] == 0);
	nvs[0] = 2;
	CHECK(ieee80211_rfid_locp_recv_open() == 0);
	CHECK(reg_mmio[0] == 0x00400000);
	ieee80211_rfid_locp_recv_close();
	CHECK(reg_mmio[0] == 0);
	nvs[0] = 3;
	CHECK(ieee80211_rfid_locp_recv_open() == 0);
	ieee80211_rfid_locp_recv_reset();
	CHECK(reg_mmio[0] == 0);
	CHECK(*(void **)(g_ic + 0x154) == NULL);

	reset_all();
	CHECK(register_ieee80211_rfid_locp_recv_cb(NULL) == -1);
	CHECK(register_ieee80211_rfid_locp_recv_cb(rfid_cb) == 0);
	CHECK(*(void **)(g_ic + 0x154) == (void *)rfid_cb);
	memset(frame, 0, sizeof(frame));
	frame[4] = 0;
	ieee80211_rfid_locp_recv(frame);
	CHECK(n_cb == 0);
	frame[4] = 1;
	ieee80211_rfid_locp_recv(frame);
	CHECK(n_cb == 1 && last_cb_arg == frame);
	unregister_ieee80211_rfid_locp_recv_cb();
	CHECK(*(void **)(g_ic + 0x154) == NULL);

	reset_all();
	CHECK(esp_wifi_register_rfid_locp_recv_cb(rfid_cb) == 0);
	CHECK(lock_depth == 0 && n_lock == 1);
	CHECK(*(void **)(g_ic + 0x154) == (void *)rfid_cb);
	esp_wifi_unregister_rfid_locp_recv_cb();
	CHECK(*(void **)(g_ic + 0x154) == NULL && n_lock == 2);
	nvs[0] = 2;
	esp_wifi_rfid_locp_recv_open();
	CHECK((reg_mmio[0] & 0x00400000) != 0 && n_lock == 3);
	esp_wifi_rfid_locp_recv_close();
	CHECK((reg_mmio[0] & 0x00400000) == 0 && n_lock == 4);
}

int
main(void)
{
	test_vendor();
	test_ets();
	test_phy();
	test_rfid();
	if (fails == 0)
		printf("NET80211-SMALL: ALL PASS\n");
	return fails != 0;
}
