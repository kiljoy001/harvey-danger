implement Test;
include "sys.m";
	sys: Sys;
include "draw.m";
Test: module { init: fn(nil: ref Draw->Context, nil: list of string); };

init(nil: ref Draw->Context, nil: list of string)
{
	fd, fd2: ref Sys->FD;
	buf: array of byte;
	d: Sys->Dir;
	n, ok: int;

	sys = load Sys Sys->PATH;
	sys->print("t4 start\n");
	buf = array[32] of byte;
	fd = sys->open("/boot/rcmain", Sys->OREAD);

	{
		n = sys->readn(fd, buf, 16);
		sys->print("readn %d\n", n);
	} exception e {
	"*" =>
		sys->print("readn EX %s\n", e);
	}

	{
		n = sys->pwrite(fd, array of byte "x", 1, big 0);
		sys->print("pwrite %d\n", n);
	} exception e {
	"*" =>
		sys->print("pwrite EX %s\n", e);
	}

	{
		d.name = "rcmain";
		n = sys->fwstat(fd, d);
		sys->print("fwstat %d\n", n);
	} exception e {
	"*" =>
		sys->print("fwstat EX %s\n", e);
	}

	{
		n = sys->export(fd, "/n", Sys->MREPL);
		sys->print("export %d\n", n);
	} exception e {
	"*" =>
		sys->print("export EX %s\n", e);
	}

	{
		(ok, c) := sys->dial("tcp!127.0.0.1!1", "");
		sys->print("dial %d\n", ok);
	} exception e {
	"*" =>
		sys->print("dial EX %s\n", e);
	}

	{
		fio := sys->file2chan("/boot", "chan");
		sys->print("file2chan %d\n", fio != nil);
	} exception e {
	"*" =>
		sys->print("file2chan EX %s\n", e);
	}

	sys->print("t4 done\n");
}
