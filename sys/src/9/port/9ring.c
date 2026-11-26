/*
 * 9ring.c - build the shared ring and slot table inside the kernel.
 *
 * The canonical sources live in the 9ring submodule.  Include them here
 * so Harvey gets the same code as the host library, with u.h, lib.h and
 * fns.h in scope for memcpy, memset and coherence.
 */

#include "u.h"
#include "../port/lib.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"
#include "../port/error.h"

#define P9RING_EXTERNAL_TYPES
#define P9RING_NO_ATOMICS
#define P9RING_NO_OFFSET_CHECKS
#define P9RING_FENCE() coherence()

extern void coherence(void);
extern void *memcpy(void *, const void *, usize);

#include "../../../../9ring/src/ring.c"
#include "../../../../9ring/src/conn.c"
