/*
 * ieee80211_ets.o replacement (B43): management-frame allocator.
 *
 * The blob computes (headroom+len+3)&~3, picks esf_buf type 5 for
 * blocks below 0x41 bytes and type 4 above, calls
 * esf_buf_alloc(NULL, type, size) and returns data+headroom through
 * the caller's pointer.  esf_buf's +0x0c is the data pointer.
 */
#include <stdint.h>
#include <stddef.h>
#include "net80211.h"

extern void *esf_buf_alloc(void *data, uint32_t type, uint32_t len);

void
ieee80211_getmgtframe(int *frm, int headroom, int len)
{
	uint32_t n = (uint32_t)(headroom + len + 3) & 0xfffffffc;
	uint32_t type = (n < 0x41) ? 5 : 4;
	void *eb = esf_buf_alloc(NULL, type, (uint16_t)n);

	if (eb != NULL)
		*frm = (int)(*(uint32_t *)((uint8_t *)eb + 0x0c) +
			     (uint32_t)headroom);
}
