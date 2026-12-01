/*
 * ieee80211_phy.o replacement (B43): PHY type and rate table setup.
 *
 * setup_ratetable copies a rate count to g_ic+0x14 and the per-rate
 * first bytes to g_ic+0x15.., and sets the phy bytes at g_ic+0x163
 * and g_ic+0x164.  phy_init then writes g_ic+0x64..+0x67.
 * phy_type_get reads the node's phy byte (+0xc) and the HT flag in
 * g_ic+0x84.
 */
#include <stdint.h>
#include "net80211.h"

#define GIC8(off)	(g_ic[(off)])
#define GIC32(off)	(*(uint32_t *)(g_ic + (off)))

/* First byte of each 16-byte rate record, from the blob's
 * .rodata2.2 (11b, 4 records) and .rodata2.3 (11g, 12 records). */
static const uint8_t rate_11b[] = {
	0x8b, 0x96, 0x82, 0x84,
};
static const uint8_t rate_11g[] = {
	0x8b, 0x96, 0x82, 0x84, 0x0c, 0x18,
	0x30, 0x60, 0x6c, 0x12, 0x24, 0x48,
};

void
ieee80211_setup_ratetable(int mode)
{
	const uint8_t *r;
	uint8_t n, i;

	GIC8(0x163) = 0;
	if (mode == 1) {
		GIC8(0x164) = 3;
		r = rate_11b;
		n = (uint8_t)sizeof(rate_11b);
	} else {
		GIC8(0x164) = 0x0b;
		r = rate_11g;
		n = (uint8_t)sizeof(rate_11g);
	}
	GIC8(0x14) = n;
	for (i = 0; i < n; i++)
		GIC8(0x15 + i) = r[i];
}

void
ieee80211_phy_init(int mode)
{
	ieee80211_setup_ratetable(mode);
	GIC8(0x64) = (mode == 3) ? 0x0c : 3;
	GIC8(0x65) = 0;
	GIC8(0x66) = 0;
	GIC8(0x67) = 4;
}

uint8_t
ieee80211_phy_type_get(void *ic, const void *node)
{
	uint8_t phy = ((const uint8_t *)node)[0x0c];

	if (phy == 1)
		return 0;
	if (phy != 3)
		return 1;
	return (*(uint32_t *)((uint8_t *)ic + 0x84) & 0x8000) ? 3 : 2;
}
