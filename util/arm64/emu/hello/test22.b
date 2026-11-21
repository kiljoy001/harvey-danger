implement Test;
include "sys.m";
	sys: Sys;
include "draw.m";
Test: module { init: fn(nil: ref Draw->Context, nil: list of string); };

init(nil: ref Draw->Context, nil: list of string)
{
	c, nc: Sys->Connection;
	buf: array of byte;
	fd: ref Sys->FD;
	n, ok: int;

	sys = load Sys Sys->PATH;
	buf = array[64] of byte;
	sys->print("t22 start\n");
	(ok, c) = sys->announce("tcp!*!6666");
	if(ok < 0) {
		sys->print("t22 announce failed\n");
		return;
	}
	sys->print("t22 announce %d dir %s\n", ok, c.dir);
	(ok, nc) = sys->listen(c);
	if(ok < 0) {
		sys->print("t22 listen failed\n");
		return;
	}
	sys->print("t22 listen %d dir %s\n", ok, nc.dir);
	fd = sys->open(nc.dir+"/data", Sys->ORDWR);
	if(fd == nil) {
		sys->print("t22 open data failed\n");
		return;
	}
	n = sys->read(fd, buf, len buf);
	sys->print("t22 read %d %s\n", n, string buf[0:n]);
	sys->write(fd, array of byte "hello host\n", 11);
	sys->print("t22 done\n");
}
