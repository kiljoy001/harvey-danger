/*
 * ieee80211_ie_vendor.o replacement (B43): ESP vendor information
 * elements.
 *
 * Every builder starts with the 7-byte ESP header:
 *   dd <len> 18 fe 34 <type> <subtype>
 * (the OUI 18:fe:34 comes from the blob's 4-byte .rodata cell).
 * The length byte counts OUI+type+subtype plus the payload.
 */
#include <stdint.h>
#include <string.h>
#include "net80211.h"

static const uint8_t esp_oui[3] = { 0x18, 0xfe, 0x34 };

uint8_t *
ieee80211_add_ie_vendor_esp_head(uint8_t *p, uint8_t type, uint8_t subtype,
				 uint8_t len)
{
	p[0] = 0xdd;
	p[1] = len;
	p[2] = esp_oui[0];
	p[3] = esp_oui[1];
	p[4] = esp_oui[2];
	p[5] = type;
	p[6] = subtype;
	return p + 7;
}

void
ieee80211_add_ie_vendor_esp_simple_pair(uint8_t *p, uint8_t p2, uint8_t p3,
					uint8_t p4, uint8_t p5,
					const void *data, uint8_t len)
{
	ieee80211_add_ie_vendor_esp_head(p, 5, 1,
					 (uint8_t)((len + 9) & 0xff));
	p[7] = p2;
	p[8] = p3;
	p[9] = p4;
	p[10] = p5;
	memcpy(p + 11, data, len);
}

uint8_t *
ieee80211_add_ie_vendor_esp_freq_annon(uint8_t *p, uint8_t p2, uint8_t p3,
				       uint32_t freq)
{
	ieee80211_add_ie_vendor_esp_head(p, 3, 1, 9);
	p[7] = p2;
	p[8] = p3;
	p[9] = (uint8_t)(freq & 0xff);
	p[10] = (uint8_t)((freq >> 8) & 0xff);
	return p + 11;
}

uint8_t *
ieee80211_add_ie_vendor_esp_now(uint8_t *p, const void *data, uint8_t len)
{
	ieee80211_add_ie_vendor_esp_head(p, 4, 1, (uint8_t)((len + 5) & 0xff));
	memcpy(p + 7, data, len);
	return p + len + 7;
}

uint8_t *
ieee80211_add_ie_vendor_esp_ssid(uint8_t *p, const void *data, uint8_t len)
{
	ieee80211_add_ie_vendor_esp_head(p, 6, 1, (uint8_t)((len + 7) & 0xff));
	p[7] = 0;
	p[8] = len;
	memcpy(p + 9, data, len);
	return p + len + 9;
}

uint8_t *
ieee80211_add_ie_vendor_esp_manufacturer(uint8_t *p, const uint8_t *mac3,
					 const void *data, uint8_t len)
{
	ieee80211_add_ie_vendor_esp_head(p, 0xdd, 1,
					 (uint8_t)((len + 8) & 0xff));
	p[7] = mac3[0];
	p[8] = mac3[1];
	p[9] = mac3[2];
	if (len != 0 && data != NULL)
		memcpy(p + 10, data, len);
	return p + len + 10;
}
