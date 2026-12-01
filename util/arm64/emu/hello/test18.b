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
			sys->print("t18 load %s failed\n", path);
			return;
		}
		sys->print("t18 --- %s\n", path);
		c->init(nil, argv);
	} exception e {
	"*" =>
		sys->print("\nt18 command raised: %s\n", e);
	}
}

init(nil: ref Draw->Context, nil: list of string)
{
	sys = load Sys Sys->PATH;
	sys->print("t18 start\n");
	# the /boot staging: ls rebuilt with /boot/... PATHs
	run("/boot/boot-ls.dis", "ls" :: "/boot" :: nil);
	sys->print("t18 done\n");
}
