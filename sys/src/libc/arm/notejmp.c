/*
 * This file is part of the Harvey operating system. It is subject to the
 * license terms of the GNU GPL v2 in the top-level LICENSE.gpl file.
 */
#include <u.h>
#include <libc.h>
#include <ureg.h>

void
notejmp(void *vr, jmp_buf j, int ret)
{
	Ureg *r = vr;

	r->r0 = ret ? ret : 1;
	r->r4 = j[2];
	r->r5 = j[3];
	r->r6 = j[4];
	r->r7 = j[5];
	r->r8 = j[6];
	r->r9 = j[7];
	r->r10 = j[8];
	r->r11 = j[9];
	r->pc = j[JMPBUFPC];
	r->sp = j[JMPBUFSP];
	noted(NRSTR);
}
