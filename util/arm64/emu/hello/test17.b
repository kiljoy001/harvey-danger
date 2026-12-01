implement Test;
include "sys.m";
	sys: Sys;
include "draw.m";
Test: module { init: fn(nil: ref Draw->Context, nil: list of string); };

Cmd: module { init: fn(nil: ref Draw->Context, argv: list of string); };

run(path: string, argv: list of string)
{
	c: Cmd;

	{
		c = load Cmd path;
		if(c == nil) {
			sys->print("t17 load %s failed\n", path);
			return;
		}
		sys->print("t17 --- %s\n", path);
		c->init(nil, argv);
	} exception e {
	"*" =>
		sys->print("\nt17 command raised: %s\n", e);
	}
}

init(nil: ref Draw->Context, nil: list of string)
{
	sys = load Sys Sys->PATH;
	sys->print("t17 start\n");
	run("/boot/echo.dis", "echo" :: "hello from a command module" :: nil);
	run("/boot/cat.dis", "cat" :: "/boot/rcmain" :: nil);
	sys->print("t17 done\n");
	# wc ends with exit, which ends this prog, so it goes last.
	run("/boot/wc.dis", "wc" :: "/boot/rcmain" :: nil);
}
