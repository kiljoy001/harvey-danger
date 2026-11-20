implement Test;
include "sys.m";
	sys: Sys;
include "draw.m";
Test: module { init: fn(nil: ref Draw->Context, nil: list of string); };

init(nil: ref Draw->Context, nil: list of string)
{
	fd: ref Sys->FD;
	dd: array of Sys->Dir;
	buf: array of byte;
	n: int;

	sys = load Sys Sys->PATH;
	sys->print("t12 start\n");
	fd = sys->open("/boot", Sys->OREAD);
	(n, dd) = sys->dirread(fd);
	sys->print("t12 dirread %d\n", n);
	fd = sys->open("/boot/rcmain", Sys->OREAD);
	buf = array[16] of byte;
	n = sys->pread(fd, buf, len buf, big 0);
	sys->print("t12 pread %d\n", n);
	sys->print("t12 done\n");
}
