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
			sys->print("t20 load %s failed\n", path);
			return;
		}
		sys->print("t20 --- %s\n", path);
		c->init(nil, argv);
	} exception e {
	"*" =>
		sys->print("\nt20 command raised: %s\n", e);
	}
}

init(nil: ref Draw->Context, nil: list of string)
{
	sys = load Sys Sys->PATH;
	sys->print("t20 start\n");
	# The stock modules, reached through a 9P server mounted at /dis.
	run("/dis/ls.dis", "ls" :: "/dis" :: nil);
	run("/dis/echo.dis", "echo" :: "hello over 9P" :: nil);
	run("/dis/cat.dis", "cat" :: "/boot/rcmain" :: nil);
	sys->print("t20 done\n");
	# wc ends with exit, which ends this prog, so it goes last.
	run("/dis/wc.dis", "wc" :: "/boot/rcmain" :: nil);
}
