implement Test;
include "sys.m";
	sys: Sys;
include "draw.m";
Test: module { init: fn(nil: ref Draw->Context, nil: list of string); };

init(nil: ref Draw->Context, nil: list of string)
{
	fd: ref Sys->FD;
	dd: array of Sys->Dir;
	n: int;

	sys = load Sys Sys->PATH;
	sys->print("t7 start\n");
	fd = sys->open("/boot", Sys->OREAD);
	(n, dd) = sys->dirread(fd);
	sys->print("t7 dirread %d\n", n);
	sys->print("t7 done\n");
}
