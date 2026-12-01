/*
 * test_net80211_mid.c - Host tests for the B44 net80211 objects:
 * ieee80211_action, ieee80211_regdomain, ieee80211_proto.
 *
 * Build (from firmware/lib80211):
 *   cc -std=c99 -Wall -Wextra -Werror -I. -DNET80211_HOST_TEST \
 *      -o /tmp/test_n11mid ieee80211_action.c ieee80211_regdomain.c \
 *      ieee80211_proto.c test/test_net80211_mid.c
 *   /tmp/test_n11mid
 */
#include <stdio.h>
#include <string.h>
#include <stdint.h>

#include "net80211.h"

static int fails;
#define CHECK(c) do { if (!(c)) { \
	printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

/* ---- globals the objects own/use --------------------------------- */
uint8_t g_ic[0x1b0];
static uint8_t nvs_area[0x500];
uint8_t *g_wifi_nvs = nvs_area;
uint8_t ccmp[8];
uint8_t BcnEb_update;

/* ---- stubs for the blob side ------------------------------------- */
static int n_sta_state, last_state, last_arg;
void ieee80211_sta_new_state(void *ic, int state, int arg)
{
	(void)ic;
	n_sta_state++;
	last_state = state;
	last_arg = arg;
}
static int n_ac, last_ac;
static uint8_t last_aifs, last_cwmin, last_cwmax;
static uint16_t last_txop;
void ic_set_ac_param(uint8_t ac, uint8_t aifs, uint8_t cwmin, uint8_t cwmax,
		     uint16_t txop)
{
	n_ac++;
	last_ac = ac;
	last_aifs = aifs;
	last_cwmin = cwmin;
	last_cwmax = cwmax;
	last_txop = txop;
}
static int n_txcb;
static void *last_txcb;
int ppRegisterTxCallback(void *fn, uint32_t idx)
{
	n_txcb++;
	last_txcb = fn;
	(void)idx;
	return 0;
}
static int n_disarm;
static void *last_disarm;
void os_timer_disarm(void *t) { n_disarm++; last_disarm = t; }
static int n_setfn;
static void *last_setfn_timer, *last_setfn_arg;
static void *last_setfn_fn;
void os_timer_setfn(void *t, void (*fn)(void *), void *arg)
{
	n_setfn++;
	last_setfn_timer = t;
	last_setfn_fn = (void *)fn;
	last_setfn_arg = arg;
}
static int n_arm;
static void *last_arm_timer;
static uint32_t last_arm_ms;
static int last_arm_rep;
void os_timer_arm(void *t, uint32_t ms, int rep)
{
	n_arm++;
	last_arm_timer = t;
	last_arm_ms = ms;
	last_arm_rep = rep;
}
/* referenced only as a function pointer, never called */
void cnx_auth_timeout(void *arg) { (void)arg; }
void ieee80211_tx_mgt_cb(void *arg) { (void)arg; }

static void
reset_all(void)
{
	memset(g_ic, 0, sizeof(g_ic));
	memset(nvs_area, 0, sizeof(nvs_area));
	memset(ccmp, 0, sizeof(ccmp));
	BcnEb_update = 0;
	n_sta_state = n_ac = n_txcb = n_disarm = n_setfn = n_arm = 0;
}

/* ================= action ========================================= */
static int s_calls, s_cat, s_act;
static void *s_ni;
static int send_h(void *ni, int cat, int act)
{
	s_calls++;
	s_ni = ni;
	s_cat = cat;
	s_act = act;
	return 0x55;
}
static int r_calls, r_cat;
static void *r_arg, *r_frame, *r_body;
static int recv_h(void *arg, void *frame, uint8_t *body)
{
	r_calls++;
	r_arg = arg;
	r_frame = frame;
	r_body = body;
	r_cat = body[0];
	return 0;
}

static void
test_action(void)
{
	uint8_t body[16];
	uint8_t frame[16];
	int obj;

	reset_all();
	memset(body, 0, sizeof(body));
	memset(frame, 0, sizeof(frame));

	CHECK(ieee80211_send_action_register(3, 0, send_h) == 0);
	CHECK(ieee80211_send_action_register(3, 1, send_h) == 0);
	CHECK(ieee80211_send_action_register(7, 0, send_h) == 0);
	CHECK(ieee80211_send_action_register(8, 1, send_h) == 0);
	CHECK(ieee80211_send_action_register(0x7f, 0, send_h) == 0);
	CHECK(ieee80211_send_action_register(3, 2, send_h) == -1);
	CHECK(ieee80211_send_action_register(7, 1, send_h) == -1);
	CHECK(ieee80211_send_action_register(8, 2, send_h) == -1);
	CHECK(ieee80211_send_action_register(0x7f, 1, send_h) == -1);
	CHECK(ieee80211_send_action_register(9, 0, send_h) == -1);

	s_calls = 0;
	CHECK(ieee80211_send_action(NULL, 3, 0) == 1);
	CHECK(s_calls == 0);
	CHECK(ieee80211_send_action(&obj, 3, 0) == 0x55);
	CHECK(s_calls == 1 && s_ni == &obj && s_cat == 3 && s_act == 0);
	CHECK(ieee80211_send_action(&obj, 8, 1) == 0x55);
	CHECK(ieee80211_send_action(&obj, 0x7f, 0) == 0x55);
	CHECK(ieee80211_send_action(&obj, 3, 2) == -1);
	CHECK(ieee80211_send_action(&obj, 9, 0) == -1);
	ieee80211_send_action_unregister(3, 0);
	CHECK(ieee80211_send_action(&obj, 3, 0) == -1);
	CHECK(ieee80211_send_action(&obj, 3, 1) == 0x55);

	/* recv dispatch: category 3 subtype 0 */
	CHECK(ieee80211_recv_action_register(3, 0, recv_h) == 0);
	CHECK(ieee80211_recv_action_register(7, 0, recv_h) == 0);
	CHECK(ieee80211_recv_action_register(8, 1, recv_h) == 0);
	CHECK(ieee80211_recv_action_register(0x7f, 0, recv_h) == 0);
	CHECK(ieee80211_recv_action_register(3, 1, recv_h) == -1);
	CHECK(ieee80211_recv_action_register(8, 2, recv_h) == -1);
	CHECK(ieee80211_recv_action_register(0x7f, 1, recv_h) == -1);
	CHECK(ieee80211_recv_action_register(9, 0, recv_h) == -1);

	body[0] = 3; body[1] = 0;
	r_calls = 0;
	ieee80211_recv_action(&obj, frame, body);
	CHECK(r_calls == 1 && r_arg == &obj && r_frame == frame &&
	      r_body == body && r_cat == 3);
	body[0] = 3; body[1] = 1;	/* no handler: recv_inval */
	r_calls = 0;
	ieee80211_recv_action(&obj, frame, body);
	CHECK(r_calls == 0);
	body[0] = 8; body[1] = 1;
	r_calls = 0;
	ieee80211_recv_action(&obj, frame, body);
	CHECK(r_calls == 1);

	/* protected frame: parse at body+ccmp[4], handler gets body */
	ccmp[4] = 4;
	memset(body, 0, sizeof(body));
	body[4] = 0x7f; body[5] = 0;
	frame[1] = 0x40;
	r_calls = 0;
	ieee80211_recv_action(&obj, frame, body);
	CHECK(r_calls == 1 && r_body == body && r_cat == 0);
	frame[1] = 0;
}

/* ================= regdomain ====================================== */
static void
set_country(uint8_t *c, uint8_t min, uint8_t cnt, uint32_t pol)
{
	c[0] = 'U'; c[1] = 'S'; c[2] = 0;
	c[3] = min;
	c[4] = cnt;
	c[5] = 20;
	*(uint32_t *)(c + 8) = pol;
}

static void
test_regdomain(void)
{
	uint8_t *def = nvs_area + 0x3fc;
	uint8_t ie[16], dest[12], out[16];

	reset_all();
	set_country(def, 1, 11, 0x1234);
	CHECK(ieee80211_regdomain_get_country() == def);
	CHECK(ieee80211_regdomain_min_chan() == 1);
	CHECK(ieee80211_regdomain_max_chan() == 11);
	CHECK(ieee80211_regdomain_chan_num() == 11);
	CHECK(ieee80211_regdomain_policy() == 0x1234);
	CHECK(ieee80211_regdomain_chan_in_range(0) == 0);
	CHECK(ieee80211_regdomain_chan_in_range(1) == 1);
	CHECK(ieee80211_regdomain_chan_in_range(11) == 1);
	CHECK(ieee80211_regdomain_chan_in_range(12) == 0);

	memset(out, 0, sizeof(out));
	CHECK(ieee80211_add_countryie(out) == out + 8);
	CHECK(out[0] == 7 && out[1] == 6);
	CHECK(out[2] == 'U' && out[3] == 'S' && out[4] == 0);
	CHECK(out[5] == 1 && out[6] == 11 && out[7] == 0x14);

	/* max > 11 is capped for active scan only when the nvs flag is 0 */
	set_country(def, 1, 13, 0);
	CHECK(ieee80211_regdomain_max_chan() == 13);
	CHECK(ieee80211_regdomain_is_active_scan(12) == 0);
	*(int32_t *)(nvs_area + 0x404) = 1;
	CHECK(ieee80211_regdomain_is_active_scan(12) == 1);

	/* country IE update */
	reset_all();
	memset(dest, 0, sizeof(dest));
	memset(ie, 0, sizeof(ie));
	ie[0] = 7; ie[1] = 6; ie[2] = 'D'; ie[3] = 'E'; ie[4] = 0;
	ie[5] = 1; ie[6] = 13; ie[7] = 14;
	CHECK(ieee80211_regdomain_update(dest, ie) == 1);
	CHECK(dest[0] == 'D' && dest[1] == 'E' && dest[2] == 0);
	CHECK(dest[3] == 1 && dest[4] == 13 && dest[5] == 14);
	CHECK(BcnEb_update == 1);
	BcnEb_update = 0;
	CHECK(ieee80211_regdomain_update(dest, ie) == 1);
	CHECK(BcnEb_update == 0);	/* unchanged record */

	/* a bad length (n < 0) and an invalid triplet are rejected */
	ie[1] = 2;
	CHECK(ieee80211_regdomain_update(dest, ie) == 0);
	ie[1] = 6; ie[5] = 0x0f; ie[6] = 1;
	memset(dest, 0, sizeof(dest));
	CHECK(ieee80211_regdomain_update(dest, ie) == 0);
	CHECK(dest[3] == 0);

	/* an IE in a BSS node overrides the default when the flag is 0 */
	reset_all();
	set_country(def, 1, 11, 0);
	{
		uint8_t node[0x160];
		uint8_t country[0x200];

		memset(node, 0, sizeof(node));
		memset(country, 0, sizeof(country));
		set_country(country + 0x13c, 3, 9, 0x22);
		*(uint8_t **)(node + 0xc0) = country;
		*(int32_t *)(node + 0x78) = 5;
		*(uint8_t **)(g_ic + 8) = node;
		CHECK(ieee80211_regdomain_get_country() == country + 0x13c);
	}

	/* update_in_connect / _in_scan write the two g_ic records */
	reset_all();
	memset(ie, 0, sizeof(ie));
	ie[0] = 7; ie[1] = 6; ie[2] = 'F'; ie[3] = 'R'; ie[4] = 0;
	ie[5] = 1; ie[6] = 13; ie[7] = 10;
	ieee80211_regdomain_update_in_scan(g_ic, ie);
	CHECK(g_ic[0x4c] == 'F' && g_ic[0x4f] == 1 && g_ic[0x50] == 13);
	ieee80211_regdomain_update_in_connect(g_ic, ie);
	CHECK(g_ic[0x13c] == 'F' && g_ic[0x13f] == 1 && g_ic[0x140] == 13);
}

/* ================= proto ========================================== */
static void
test_proto(void)
{
	uint8_t rs[16], wme[26], bssid[6] = { 1, 2, 3, 4, 5, 6 };
	uint8_t node[0x100];
	uint8_t icbuf[0x1b0];

	reset_all();
	memset(icbuf, 0, sizeof(icbuf));
	ieee80211_proto_attach(icbuf);
	CHECK(*(uint32_t *)(icbuf + 0x10) == 0x00040000);
	CHECK(n_txcb == 1 && last_txcb == (void *)ieee80211_tx_mgt_cb);

	ieee80211_set_shortslottime(icbuf, 1);
	CHECK(*(uint32_t *)(icbuf + 0x10) == 0x00040400);
	ieee80211_set_shortslottime(icbuf, 0);
	CHECK(*(uint32_t *)(icbuf + 0x10) == 0x00040000);

	memset(rs, 0, sizeof(rs));
	rs[0] = 7;
	rs[1] = 2; rs[2] = 4; rs[3] = 11; rs[4] = 12;
	rs[5] = 22; rs[6] = 24; rs[7] = 48;
	CHECK(ieee80211_iserp_rateset(rs) == 1);
	rs[6] = 36;
	CHECK(ieee80211_iserp_rateset(rs) == 0);
	rs[6] = 24; rs[7] = 48; rs[0] = 6;
	CHECK(ieee80211_iserp_rateset(rs) == 0);
	rs[0] = 7; rs[5] = 48; rs[6] = 12;
	CHECK(ieee80211_iserp_rateset(rs) == 0);	/* 48 before 12 */

	memset(wme, 0, sizeof(wme));
	for (int i = 0; i < 4; i++) {
		wme[2 + i * 6 + 0] = (uint8_t)(0x10 + i);
		wme[2 + i * 6 + 1] = (uint8_t)(0x20 + i);
		wme[2 + i * 6 + 2] = (uint8_t)(0x30 + i);
		wme[2 + i * 6 + 3] = (uint8_t)(0x40 + i);
	}
	ieee80211_wme_initparams();
	ieee80211_wme_updateparams(NULL, wme);
	CHECK(n_ac == 4);
	CHECK(last_ac == 3 && last_aifs == 0x13 && last_cwmin == 0x23 &&
	      last_cwmax == 0x33 && last_txop == 0x43);

	reset_all();
	memset(node, 0, sizeof(node));
	memset(g_ic, 0, sizeof(g_ic));
	*(uint8_t **)(g_ic + 8) = node;
	g_ic[0x18a] = 6;
	ieee80211_mlme_connect_bss(bssid, 1, 1);
	CHECK(*(uint32_t *)(node + 0xc0) == (uint32_t)(uintptr_t)bssid);
	CHECK(memcmp(node + 0x7c, bssid, 6) == 0);
	CHECK(n_sta_state == 1 && last_state == 2 && last_arg == 0xb0);
	CHECK(n_disarm == 1 && last_disarm == node + 4);
	CHECK(n_setfn == 1 && last_setfn_timer == node + 4 &&
	      last_setfn_fn == (void *)cnx_auth_timeout && last_setfn_arg == NULL);
	CHECK(n_arm == 1 && last_arm_ms == 0x1f40 && last_arm_rep == 0);

	reset_all();
	memset(node, 0, sizeof(node));
	memset(g_ic, 0, sizeof(g_ic));
	*(uint8_t **)(g_ic + 8) = node;
	ieee80211_mlme_connect_bss(bssid, 1, 0);
	CHECK(last_state == 3 && last_arg == 0x20 && last_arm_ms == 1000);
	ieee80211_mlme_connect_bss(bssid, 0, 0);
	CHECK(last_state == 3 && last_arg == 0);
}

int
main(void)
{
	test_action();
	test_regdomain();
	test_proto();
	if (fails == 0)
		printf("NET80211-MID: ALL PASS\n");
	return fails != 0;
}
