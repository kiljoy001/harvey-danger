implement Test;
include "sys.m";
	sys: Sys;
include "draw.m";
Test: module { init: fn(nil: ref Draw->Context, nil: list of string); };

# test24 - pass 2 and listen under load.
#
# Four peers connect at the same time and each sends Body bytes while the
# guest is still accepting and relaying the others.  Each accepted
# connection gets its own spawned relay and its own file, so the listen
# queue, several Sys->stream copies and several VM threads all run at
# once.  The sum of the stream returns and the file sizes must both be
# Nconn*Body.

Nconn: con 4;
Body: con 32768;

Done: adt {
	n: int;
};

relay(src: ref Sys->FD, dst: ref Sys->FD, done: chan of int, i: int)
{
	n: int;

	n = sys->stream(src, dst, 4096);
	dst = nil;
	sys->print("t24 relay %d %d\n", i, n);
	done <-= n;
}

init(nil: ref Draw->Context, nil: list of string)
{
	c, nc: Sys->Connection;
	buf: array of byte;
	fd, out: ref Sys->FD;
	done: chan of int;
	sum, n, ok, i: int;
	st: Sys->Dir;

	sys = load Sys Sys->PATH;
	buf = array[64] of byte;
	done = chan[4] of int;
	sys->print("t24 start\n");
	(ok, c) = sys->announce("tcp!*!6668");
	if(ok < 0) {
		sys->print("t24 announce failed\n");
		return;
	}
	for(i = 0; i < Nconn; i++) {
		(ok, nc) = sys->listen(c);
		if(ok < 0) {
			sys->print("t24 listen failed\n");
			return;
		}
		fd = sys->open(nc.dir+"/data", Sys->ORDWR);
		if(fd == nil) {
			sys->print("t24 open data failed\n");
			return;
		}
		out = sys->create("/mnt/t24."+string i, Sys->OWRITE, 8r666);
		if(out == nil) {
			sys->print("t24 create failed\n");
			return;
		}
		spawn relay(fd, out, done, i);
		fd = nil;
		out = nil;
	}
	sum = 0;
	for(i = 0; i < Nconn; i++)
		sum += <-done;
	sys->print("t24 streamed %d\n", sum);
	n = 0;
	for(i = 0; i < Nconn; i++) {
		(ok, st) = sys->stat("/mnt/t24."+string i);
		if(ok < 0) {
			sys->print("t24 stat %d failed\n", i);
			return;
		}
		n += int st.length;
	}
	sys->print("t24 files %d\n", n);
	if(sum == Nconn*Body && n == Nconn*Body)
		sys->print("t24 done\n");
	else
		sys->print("t24 short sum %d files %d want %d\n",
			sum, n, Nconn*Body);
}
