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
	buf: array of byte;
	n, ok: int;

	sys = load Sys Sys->PATH;
	sys->print("t9 start\n");
	fd = sys->open("/boot", Sys->OREAD);
	(n, dd) = sys->dirread(fd);
	sys->print("t9 dirread %d\n", n);
	(ok, d) = sys->stat("/boot/rcmain");
	sys->print("t9 stat %d\n", ok);
	(ok, d) = sys->fstat(fd);
	sys->print("t9 fstat %d\n", ok);
	buf = array of byte "Hello";
	(ok, n, n) = sys->byte2char(buf, 0);
	sys->print("t9 byte2char %d\n", ok);
	buf = array[8] of byte;
	sys->print("t9 char2byte %d\n", sys->char2byte(16r00e9, buf, 0));
	sys->print("t9 done\n");
}
