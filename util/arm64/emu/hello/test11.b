implement Test;
include "sys.m";
	sys: Sys;
include "draw.m";
Test: module { init: fn(nil: ref Draw->Context, nil: list of string); };

init(nil: ref Draw->Context, nil: list of string)
{
	fd: ref Sys->FD;
	buf: array of byte;
	n, ok, i: int;

	sys = load Sys Sys->PATH;
	sys->print("t11 start\n");
	fd = sys->open("/boot/rcmain", Sys->OREAD);
	buf = array[16] of byte;
	n = sys->pread(fd, buf, len buf, big 0);
	sys->print("t11 pread %d\n", n);
	buf = array of byte "Hello";
	(ok, n, i) = sys->byte2char(buf, 0);
	sys->print("t11 byte2char %d\n", ok);
	buf = array[8] of byte;
	sys->print("t11 char2byte %d\n", sys->char2byte(16r00e9, buf, 0));
	sys->print("t11 done\n");
}
