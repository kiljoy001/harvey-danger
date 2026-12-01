implement Test;
include "sys.m";
	sys: Sys;
include "draw.m";
Test: module { init: fn(nil: ref Draw->Context, nil: list of string); };

init(nil: ref Draw->Context, nil: list of string)
{
	buf: array of byte;
	fds: array of ref Sys->FD;
	n, ok: int;
	d: Sys->Dir;
	fd: ref Sys->FD;

	sys = load Sys Sys->PATH;
	sys->print("t3 start\n");

	buf = array[8] of byte;
	{
		n = sys->char2byte(16r00e9, buf, 0);
		sys->print("char2byte %d\n", n);
	} exception e {
	"*" =>
		sys->print("char2byte EX %s\n", e);
	}

	{
		n = sys->utfbytes(array of byte "Hello", 5);
		sys->print("utfbytes %d\n", n);
	} exception e {
	"*" =>
		sys->print("utfbytes EX %s\n", e);
	}

	{
		sys->print("millisec %d\n", sys->millisec());
	} exception e {
	"*" =>
		sys->print("millisec EX %s\n", e);
	}

	{
		sys->print("sleep %d\n", sys->sleep(20));
	} exception e {
	"*" =>
		sys->print("sleep EX %s\n", e);
	}

	{
		sys->werrstr("a test error");
		sys->print("werrstr %r\n");
	} exception e {
	"*" =>
		sys->print("werrstr EX %s\n", e);
	}

	{
		sys->print("chdir %d\n", sys->chdir("/boot"));
	} exception e {
	"*" =>
		sys->print("chdir EX %s\n", e);
	}

	{
		fds = array[2] of ref Sys->FD;
		n = sys->pipe(fds);
		sys->print("pipe %d %d %d\n", n, fds[0] != nil, fds[1] != nil);
	} exception e {
	"*" =>
		sys->print("pipe EX %s\n", e);
	}

	{
		sys->print("pctl %d\n", sys->pctl(0, nil));
	} exception e {
	"*" =>
		sys->print("pctl EX %s\n", e);
	}

	{
		fd := sys->create("/boot/nope", Sys->OWRITE, 8r666);
		sys->print("create %d\n", fd != nil);
	} exception e {
	"*" =>
		sys->print("create EX %s\n", e);
	}

	{
		sys->print("remove %d\n", sys->remove("/boot/rcmain"));
	} exception e {
	"*" =>
		sys->print("remove EX %s\n", e);
	}

	{
		d.name = "rcmain";
		sys->print("wstat %d\n", sys->wstat("/boot/rcmain", d));
	} exception e {
	"*" =>
		sys->print("wstat EX %s\n", e);
	}

	{
		sys->print("mount %d\n", sys->mount(nil, nil, "/n", Sys->MREPL, ""));
	} exception e {
	"*" =>
		sys->print("mount EX %s\n", e);
	}

	{
		sys->print("unmount %d\n", sys->unmount("/n", ""));
	} exception e {
	"*" =>
		sys->print("unmount EX %s\n", e);
	}

	{
		fd := sys->fauth(nil, "");
		sys->print("fauth %d\n", fd != nil);
	} exception e {
	"*" =>
		sys->print("fauth EX %s\n", e);
	}

	{
		(ok, c) := sys->announce("tcp!*!0");
		sys->print("announce %d\n", ok);
	} exception e {
	"*" =>
		sys->print("announce EX %s\n", e);
	}

	sys->print("t3 done\n");
}
