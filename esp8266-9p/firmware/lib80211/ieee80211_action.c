/*
 * ieee80211_action.o replacement (B44): management-action registry.
 *
 * Categories (802.11): 3 = block ack (two subtypes on TX), 7 = HT
 * (one), 8 = SA query (two), 0x7f = vendor (one).  The blob keeps
 * one function-pointer table per (category, direction) in .data and a
 * default send_inval/recv_inval for unknown categories.  Dispatch
 * reads body[0]/body[1]; for a protected frame the *parse* pointer is
 * shifted by ccmp+4 but the handler still receives the original body.
 */
#include <stdint.h>
#include <stddef.h>
#include "net80211.h"

static int
send_inval(void *ni, int category, int action)
{
	(void)ni; (void)category; (void)action;
	return -1;
}

static int
recv_inval(void *arg, void *frame, uint8_t *body)
{
	(void)arg; (void)frame; (void)body;
	return -1;
}

static ieee80211_send_action_fn ba_send[2];
static ieee80211_send_action_fn ht_send[1];
static ieee80211_send_action_fn sa_send[2];
static ieee80211_send_action_fn vendor_send[1];
static ieee80211_recv_action_fn ba_recv[1];
static ieee80211_recv_action_fn ht_recv[1];
static ieee80211_recv_action_fn sa_recv[2];
static ieee80211_recv_action_fn vendor_recv[1];

int
ieee80211_send_action_register(int category, uint32_t subtype,
			       ieee80211_send_action_fn fn)
{
	switch (category) {
	case 3:
		if (subtype >= 2)
			return -1;
		ba_send[subtype] = fn;
		return 0;
	case 7:
		if (subtype != 0)
			return -1;
		ht_send[0] = fn;
		return 0;
	case 8:
		if (subtype >= 2)
			return -1;
		sa_send[subtype] = fn;
		return 0;
	case 0x7f:
		if (subtype != 0)
			return -1;
		vendor_send[0] = fn;
		return 0;
	default:
		return -1;
	}
}

void
ieee80211_send_action_unregister(int category, uint32_t subtype)
{
	(void)ieee80211_send_action_register(category, subtype, send_inval);
}

int
ieee80211_send_action(void *ni, int category, uint32_t action)
{
	ieee80211_send_action_fn h = send_inval;

	switch (category) {
	case 3:
		if (action < 2)
			h = ba_send[action];
		break;
	case 7:
		if (action == 0)
			h = ht_send[0];
		break;
	case 8:
		if (action < 2)
			h = sa_send[action];
		break;
	case 0x7f:
		if (action == 0)
			h = vendor_send[0];
		break;
	default:
		break;
	}
	if (ni == NULL)
		return 1;
	return h(ni, category, (int)action);
}

int
ieee80211_recv_action_register(int category, uint32_t subtype,
			       ieee80211_recv_action_fn fn)
{
	switch (category) {
	case 3:
		if (subtype != 0)
			return -1;
		ba_recv[0] = fn;
		return 0;
	case 7:
		if (subtype != 0)
			return -1;
		ht_recv[0] = fn;
		return 0;
	case 8:
		if (subtype >= 2)
			return -1;
		sa_recv[subtype] = fn;
		return 0;
	case 0x7f:
		if (subtype != 0)
			return -1;
		vendor_recv[0] = fn;
		return 0;
	default:
		return -1;
	}
}

void
ieee80211_recv_action_unregister(int category, uint32_t subtype)
{
	(void)ieee80211_recv_action_register(category, subtype, recv_inval);
}

void
ieee80211_recv_action(void *arg, void *frame, uint8_t *body)
{
	ieee80211_recv_action_fn h = recv_inval;
	const uint8_t *p = body;
	uint8_t category, subtype;

	if ((((const uint8_t *)frame)[1] & 0x40) != 0)
		p = body + *(const int32_t *)(ccmp + 4);
	category = p[0];
	subtype = p[1];
	switch (category) {
	case 3:
		if (subtype == 0)
			h = ba_recv[0];
		break;
	case 7:
		if (subtype == 0)
			h = ht_recv[0];
		break;
	case 8:
		if (subtype < 2)
			h = sa_recv[subtype];
		break;
	case 0x7f:
		h = vendor_recv[0];
		break;
	default:
		break;
	}
	h(arg, frame, body);
}
