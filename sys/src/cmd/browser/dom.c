#include <u.h>
#include <libc.h>
#include "dom.h"

/*
 * One's complement sum, as IL uses: the checksum field is included
 * in the verification sum, so a valid message sums to 0xFFFF.  An
 * odd trailing byte is padded with zero on the right.
 */
uint
domcksum(uchar *p, int n)
{
	uint s;
	int i;

	s = 0;
	for(i = 0; i + 1 < n; i += 2)
		s += (uint)p[i]<<8 | p[i+1];
	if(n & 1)
		s += (uint)p[n-1]<<8;
	while(s>>16)
		s = (s & 0xFFFF) + (s>>16);
	return s;
}

int
domcheck(uchar *p, int n)
{
	if(n < DomHdr || n != Domlen(p))
		return 0;
	return domcksum(p, n) == 0xFFFF;
}

void
domseal(uchar *p, int n)
{
	uint s;

	Domput2(p, 0);
	s = domcksum(p, n);
	Domput2(p, ~s & 0xFFFF);
}
