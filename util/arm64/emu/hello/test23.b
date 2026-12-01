implement Test;
include "sys.m";
	sys: Sys;
include "draw.m";
Test: module { init: fn(nil: ref Draw->Context, nil: list of string); };

relay(src, dst: ref Sys->FD)
{
	sys->stream(src, dst, 128);
}

init(nil: ref Draw->Context, nil: list of string)
{
	c: Sys->Connection;
	buf: array of byte;
	fds: array of ref Sys->FD;
	n, ok: int;

	sys = load Sys Sys->PATH;
	buf = array[64] of byte;
	fds = array[2] of ref Sys->FD;
	sys->print("t23 start\n");
	(ok, c) = sys->dial("tcp!192.168.2.2!7777", nil);
	if(ok < 0) {
		sys->print("t23 dial failed\n");
		return;
	}
	n = sys->read(c.dfd, buf, len buf);
	sys->print("t23 read %d %s\n", n, string buf[0:n]);
	sys->write(c.dfd, array of byte "ping\n", 5);
	ok = sys->pipe(fds);
	if(ok < 0) {
		sys->print("t23 pipe failed\n");
		return;
	}
	# The relay runs while this prog blocks in read: that needs a second
	# VM thread (release()/acquire()).
	spawn relay(c.dfd, fds[1]);
	fds[1] = nil;
	n = sys->read(fds[0], buf, len buf);
	sys->print("t23 pipe %d %s\n", n, string buf[0:n]);
	sys->print("t23 done\n");
}
