implement Test;
include "sys.m";
	sys: Sys;
include "draw.m";
Test: module { init: fn(nil: ref Draw->Context, nil: list of string); };

init(nil: ref Draw->Context, nil: list of string)
{
	fd: ref Sys->FD;
	dd: array of Sys->Dir;
	l: list of string;
	n, i, ok: int;
	buf: array of byte;

	sys = load Sys Sys->PATH;
	sys->print("t6 start\n");
	fd = sys->open("/boot", Sys->OREAD);
	(n, dd) = sys->dirread(fd);
	sys->print("t6 dirread %d\n", n);
	(n, l) = sys->tokenize("one two three", " ");
	sys->print("t6 tokenize %d\n", n);
	for(; l != nil; l = tl l)
		;
	buf = array of byte "Hello";
	(ok, n, i) = sys->byte2char(buf, 0);
	sys->print("t6 byte2char %d\n", ok);
	sys->print("t6 done\n");
}
