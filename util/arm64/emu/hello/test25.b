implement Test;
include "sys.m";
	sys: Sys;
include "draw.m";
Test: module { init: fn(nil: ref Draw->Context, nil: list of string); };

# test25 - Sys->stream with a buffer larger than the destination can
# take in one write.
#
# The peer sends 512K; the relay copies the connection into a pipe with
# a 512K buffer, and a Harvey pipe holds 256K, so its qwrite() returns a
# short count and stream() has to write the rest rather than drop it.
# The main prog drains the pipe in 4K reads and checks the pattern, so
# both a lost tail and a misplaced chunk show up.

Total: con 512*1024;
Pattern(off: int): byte
{
	return byte ((off*7+13) & 255);
}

relay(src: ref Sys->FD, dst: ref Sys->FD, done: chan of int)
{
	n: int;

	n = sys->stream(src, dst, 512*1024);
	dst = nil;
	sys->print("t25 relay %d\n", n);
	done <-= n;
}

init(nil: ref Draw->Context, nil: list of string)
{
	c: Sys->Connection;
	buf: array of byte;
	fds: array of ref Sys->FD;
	done: chan of int;
	got, want, n, ok, i, bad: int;

	sys = load Sys Sys->PATH;
	buf = array[4096] of byte;
	fds = array[2] of ref Sys->FD;
	done = chan[1] of int;
	want = Total;
	sys->print("t25 start\n");
	(ok, c) = sys->dial("tcp!192.168.2.2!7777", nil);
	if(ok < 0) {
		sys->print("t25 dial failed\n");
		return;
	}
	if(sys->pipe(fds) < 0) {
		sys->print("t25 pipe failed\n");
		return;
	}
	spawn relay(c.dfd, fds[1], done);
	fds[1] = nil;
	got = 0;
	bad = 0;
	while(got < want) {
		n = sys->read(fds[0], buf, len buf);
		if(n <= 0)
			break;
		for(i = 0; i < n; i++)
			if(buf[i] != Pattern(got+i))
				bad++;
		got += n;
	}
	n = <-done;
	sys->print("t25 read %d stream %d\n", got, n);
	if(got == want && n == want && bad == 0)
		sys->print("t25 done\n");
	else
		sys->print("t25 short read %d stream %d bad %d\n", got, n, bad);
}
