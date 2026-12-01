implement Test;
include "sys.m";
	sys: Sys;
include "draw.m";
Test: module { init: fn(nil: ref Draw->Context, nil: list of string); };

init(nil: ref Draw->Context, nil: list of string)
{
	fd: ref Sys->FD;
	dd: array of Sys->Dir;
	d: Sys->Dir;
	l: list of string;
	s, keep: string;
	buf: array of byte;
	n, ok, i, j: int;

	sys = load Sys Sys->PATH;
	sys->print("t13 start\n");

	# Allocate and free under load; the pool must survive growth.
	for(i = 0; i < 120; i++) {
		buf = array[(i%37)*13+1] of byte;
		buf[0] = byte (i & 16rff);
		s = "x";
		for(j = 0; j < i%9; j++)
			s += "abcdefgh";
		if(i%11 == 0)
			keep = s;
		fd = sys->open("/boot", Sys->OREAD);
		(n, dd) = sys->dirread(fd);
		if(i%17 == 0) {
			(ok, d) = sys->fstat(fd);
			sys->print("t13 %d dirread %d fstat %d\n", i, n, ok);
		}
		(n, l) = sys->tokenize(s, "b");
		if(i%13 == 0)
			sys->print("t13 %d tokenize %d len %d\n", i, n, len s);
		buf = array of byte "Hello";
		(ok, n, j) = sys->byte2char(buf, 0);
		if(i%19 == 0)
			sys->print("t13 %d byte2char %d\n", i, ok);
	}
	sys->print("t13 done keep %d\n", len keep);
}
