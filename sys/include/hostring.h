/*
 * hostring.h - Harvey's view of the shared 9P ring ABI.
 *
 * The layout and slot table live in the 9ring submodule so the host,
 * Harvey and Purgatorio cannot drift apart.  u.h supplies u8..u64, the
 * rings are fenced with coherence(), and lib.h defines offsetof as an
 * address cast, so the compile-time offset checks are left out.
 */

#ifndef _HOSTRING_H_
#define _HOSTRING_H_

#define P9RING_EXTERNAL_TYPES
#define P9RING_NO_ATOMICS
#define P9RING_NO_OFFSET_CHECKS
#define P9RING_FENCE() coherence()

extern void coherence(void);
extern void *memcpy(void *, const void *, usize);

#include <9ring.h>

#endif /* _HOSTRING_H_ */
