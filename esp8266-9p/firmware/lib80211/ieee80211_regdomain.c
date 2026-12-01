/*
 * ieee80211_regdomain.o replacement (B44): country IE and channel
 * range helpers.
 *
 * The country record is 12 bytes at the nvs default (g_wifi_nvs+0x3fc)
 * or, when the nvs override flag is clear and a BSS node carries a
 * country element, at node->country+0x13c:
 *   +0..2 country string, +3 min chan, +4 channel count,
 *   +5 max power, +8 u32 policy.
 */
#include <stdint.h>
#include <string.h>
#include "net80211.h"

#define COUNTRY_LEN		12
#define NVS_DEFAULT_COUNTRY	(g_wifi_nvs + 0x3fc)
#define NVS_REGDOMAIN_FLAG	(*(int32_t *)(g_wifi_nvs + 0x404))

uint8_t *
ieee80211_regdomain_get_country(void)
{
	uint8_t *def = NVS_DEFAULT_COUNTRY;

	if (NVS_REGDOMAIN_FLAG == 0) {
		uint8_t *ni = *(uint8_t **)(g_ic + 8);

		if (ni != NULL && *(int32_t *)(ni + 0x78) == 5) {
			uint8_t *c = *(uint8_t **)(ni + 0xc0);

			if (c != NULL && c[0x13f] != 0)
				return c + 0x13c;
		}
	}
	return def;
}

uint8_t *
ieee80211_add_countryie(uint8_t *p)
{
	uint8_t *c = ieee80211_regdomain_get_country();

	p[0] = 7;
	p[1] = 6;
	p[2] = c[0];
	p[3] = c[1];
	p[4] = c[2];
	p[5] = c[3];
	p[6] = c[4];
	p[7] = 0x14;
	return p + 8;
}

uint8_t
ieee80211_regdomain_max_chan(void)
{
	uint8_t *c = ieee80211_regdomain_get_country();

	return (uint8_t)(c[3] + c[4] - 1);
}

uint8_t
ieee80211_regdomain_min_chan(void)
{
	return ieee80211_regdomain_get_country()[3];
}

uint8_t
ieee80211_regdomain_chan_num(void)
{
	return ieee80211_regdomain_get_country()[4];
}

uint32_t
ieee80211_regdomain_policy(void)
{
	return *(uint32_t *)(ieee80211_regdomain_get_country() + 8);
}

int
ieee80211_regdomain_chan_in_range(uint32_t chan)
{
	chan &= 0xff;
	if (chan > ieee80211_regdomain_max_chan())
		return 0;
	return chan >= ieee80211_regdomain_min_chan();
}

int
ieee80211_regdomain_is_active_scan(uint32_t chan)
{
	uint8_t max;

	chan &= 0xff;
	max = ieee80211_regdomain_max_chan();
	if (NVS_REGDOMAIN_FLAG == 0 && max > 0xb)
		max = 0xb;
	if (chan > max)
		return 0;
	return ieee80211_regdomain_chan_in_range(chan);
}

/*
 * Parse a country IE into the 12-byte record.  The blob keeps the last
 * triplet whose channel range fits 4 GHz; the record is only committed
 * when its minimum channel is non-zero, and BcnEb_update is set when
 * the record actually changed.
 */
int
ieee80211_regdomain_update(uint8_t *dest, const uint8_t *ie)
{
	uint8_t tmp[COUNTRY_LEN];
	const uint8_t *p, *end;
	uint8_t minc = 0, count = 0, pw = 0;
	int seen = 0;
	int n;

	if (dest == NULL || ie == NULL)
		return 0;
	n = ((int)ie[1] - 3) / 3;
	if ((uint32_t)(n & 0xff) >= 0x55)
		return 0;

	memset(tmp, 0, sizeof(tmp));
	tmp[0] = ie[2];
	tmp[1] = ie[3];
	tmp[2] = ie[4];
	p = ie + 5;
	end = ie + n * 3 + 5;
	for (; p != end; p += 3) {
		if (p[0] < 0xf && (uint32_t)p[1] + p[0] < 0x10) {
			seen = 1;
			minc = p[0];
			count = p[1];
			pw = p[2];
		}
	}
	if (seen) {
		tmp[3] = minc;
		tmp[4] = count;
		tmp[5] = pw;
	}
	if (tmp[3] != 0) {
		if (memcmp(dest, tmp, sizeof(tmp)) == 0)
			return 1;
		memcpy(dest, tmp, sizeof(tmp));
		BcnEb_update = 1;
		return 1;
	}
	return 0;
}

void
ieee80211_regdomain_update_in_connect(void *ic, const uint8_t *ie)
{
	(void)ieee80211_regdomain_update((uint8_t *)ic + 0x13c, ie);
}

void
ieee80211_regdomain_update_in_scan(void *ic, const uint8_t *ie)
{
	(void)ieee80211_regdomain_update((uint8_t *)ic + 0x4c, ie);
}
