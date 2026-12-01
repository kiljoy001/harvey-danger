implement Spawn;

include "sys.m";
	sys: Sys;
include "draw.m";

Spawn: module
{
	init:	fn(ctxt: ref Draw->Context, argv: list of string);
};

worker(n: int)
{
	sys->print("spawn: worker %d start\n", n);
	sys->sleep(100 * n);
	sys->print("spawn: worker %d end\n", n);
}

init(nil: ref Draw->Context, nil: list of string)
{
	sys = load Sys Sys->PATH;
	sys->print("spawn: start\n");
	spawn worker(2);
	spawn worker(1);
	sys->sleep(400);
	sys->print("spawn: done\n");
}
