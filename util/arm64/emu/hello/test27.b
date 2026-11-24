implement Test;
include "sys.m";
	sys: Sys;
include "draw.m";
Test: module { init: fn(nil: ref Draw->Context, nil: list of string); };

# test27 - export a tree over 9P and mount it back through the same
# namespace, entirely inside the runner.
#
# One prog announces, listens and serves /mnt/pub with Sys->export; the
# main prog dials that listener, mounts the connection with Sys->mount,
# reads a file through the mount and compares it with what it wrote.
# Both halves are emu's own: devsrv on one side, devmnt on the other.

exporter(ready: chan of int)
{
	c, nc: Sys->Connection;
	fd: ref Sys->FD;
	ok: int;

	(ok, c) = sys->announce("tcp!*!6667");
	if(ok < 0){
		sys->print("t27 announce failed: %s\n", sys->sprint("%r"));
		ready <-= -1;
		return;
	}
	ready <-= 0;
	(ok, nc) = sys->listen(c);
	if(ok < 0){
		sys->print("t27 listen failed: %s\n", sys->sprint("%r"));
		return;
	}
	fd = sys->open(nc.dir+"/data", Sys->ORDWR);
	if(fd == nil){
		sys->print("t27 accept failed: %s\n", sys->sprint("%r"));
		return;
	}
	ok = sys->export(fd, "/mnt/pub", Sys->EXPASYNC);
	sys->print("t27 export %d %s\n", ok, sys->sprint("%r"));
}

init(nil: ref Draw->Context, nil: list of string)
{
	buf: array of byte;
	c: Sys->Connection;
	fd: ref Sys->FD;
	ready: chan of int;
	n, ok: int;

	sys = load Sys Sys->PATH;
	buf = array[64] of byte;
	ready = chan[1] of int;
	sys->print("t27 start\n");

	if(sys->create("/mnt/pub", Sys->OREAD, Sys->DMDIR|8r777) == nil &&
	   sys->open("/mnt/pub", Sys->OREAD) == nil){
		sys->print("t27 mkdir failed: %s\n", sys->sprint("%r"));
		return;
	}
	fd = sys->create("/mnt/pub/pub.txt", Sys->OWRITE, 8r666);
	if(fd == nil){
		sys->print("t27 create failed: %s\n", sys->sprint("%r"));
		return;
	}
	sys->write(fd, array of byte "exported\n", 9);
	fd = nil;

	spawn exporter(ready);
	if(<-ready < 0)
		return;

	(ok, c) = sys->dial("tcp!192.168.2.2!6767", nil);
	if(ok < 0){
		sys->print("t27 dial failed: %s\n", sys->sprint("%r"));
		return;
	}
	if(sys->create("/mnt/self", Sys->OREAD, Sys->DMDIR|8r777) == nil &&
	   sys->open("/mnt/self", Sys->OREAD) == nil){
		sys->print("t27 mkdir self failed: %s\n", sys->sprint("%r"));
		return;
	}
	if(sys->mount(c.dfd, nil, "/mnt/self", Sys->MREPL, "") < 0){
		sys->print("t27 mount failed: %s\n", sys->sprint("%r"));
		return;
	}
	fd = sys->open("/mnt/self/pub.txt", Sys->OREAD);
	if(fd == nil){
		sys->print("t27 open failed: %s\n", sys->sprint("%r"));
		return;
	}
	n = sys->read(fd, buf, len buf);
	sys->print("t27 read %d %s", n, string buf[0:n]);
	if(n == 9 && string buf[0:n] == "exported\n")
		sys->print("t27 done\n");
	else
		sys->print("t27 bad data\n");
}
