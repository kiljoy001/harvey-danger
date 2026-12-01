implement Test;
include "sys.m";
	sys: Sys;
include "draw.m";
Test: module { init: fn(nil: ref Draw->Context, nil: list of string); };

init(nil: ref Draw->Context, nil: list of string)
{
	c: Sys->Connection;
	buf: array of byte;
	fd: ref Sys->FD;
	n, ok: int;

	sys = load Sys Sys->PATH;
	buf = array[64] of byte;
	sys->print("t21 start\n");
	(ok, c) = sys->dial("tcp!192.168.2.2!7777", nil);
	if(ok < 0) {
		sys->print("t21 dial failed\n");
		return;
	}
	sys->print("t21 dial %d dir %s\n", ok, c.dir);
	n = sys->read(c.dfd, buf, len buf);
	sys->print("t21 read %d %s\n", n, string buf[0:n]);
	n = sys->write(c.dfd, array of byte "ping\n", 5);
	sys->print("t21 write %d\n", n);
	# stream() copies until the peer closes; write it to the ramfs at
	# /mnt and read it back (a single-threaded VM cannot let a spawned
	# relay run while this prog blocks in the copy loop).
	fd = sys->create("/mnt/t21.out", Sys->OWRITE, 8r666);
	sys->print("t21 create %d\n", fd != nil);
	if(fd == nil) {
		sys->print("t21 create failed\n");
		return;
	}
	n = sys->stream(c.dfd, fd, 128);
	sys->print("t21 stream %d\n", n);
	fd = nil;
	fd = sys->open("/mnt/t21.out", Sys->OREAD);
	if(fd == nil) {
		sys->print("t21 reopen failed\n");
		return;
	}
	n = sys->read(fd, buf, len buf);
	sys->print("t21 file %d %s\n", n, string buf[0:n]);
	sys->print("t21 done\n");
}
