/*
 * Host hooks the emu sources expect and that Harvey's libc does not
 * provide.
 *
 * This file used to carry the runner's whole syscall layer - kopen,
 * kread, kwrite, mount, fd groups - written directly on Harvey file
 * descriptors.  That layer is now emu's own: chan.c, sysfile.c, pgrp.c
 * and the devices, with the host file system behind #U (devharvey.c).
 * Keeping it here would have meant two namespaces, one of which cannot
 * mount anything.
 */
#include "dat.h"
#include "fns.h"
#include "error.h"

/* lib9.h routes strdup here so that its memory comes from emu's pool,
 * not from libc's allocator (which emu_free cannot free). */
char*
emu_strdup(const char *s)
{
	char *p;
	usize n;

	n = strlen(s) + 1;
	p = malloc(n);
	if(p != nil)
		memmove(p, s, n);
	return p;
}
