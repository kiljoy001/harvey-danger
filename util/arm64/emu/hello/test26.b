implement Test;
include "sys.m";
	sys: Sys;
include "draw.m";
Test: module { init: fn(nil: ref Draw->Context, nil: list of string); };

# test26 - file descriptors survive a garbage collection.
#
# A Sys->FD is closed when its object is collected, so every object that
# a Dis reference can still reach must be marked.  A P2R() that evaluated
# its argument more than once made Sys->pipe leak two extra FD objects per
# end; the collector then closed their (already reused) descriptor numbers
# and the pipe the program was still holding died at the next idle GC.
# Sleeping here forces that GC.

init(nil: ref Draw->Context, nil: list of string)
{
	fds: array of ref Sys->FD;
	buf: array of byte;
	n, k, ok: int;
	st: Sys->Dir;

	sys = load Sys Sys->PATH;
	buf = array[4] of byte;
	fds = array[2] of ref Sys->FD;
	fd: ref Sys->FD;
	sys->print("t26 start\n");
	if(sys->pipe(fds) < 0) {
		sys->print("t26 pipe failed\n");
		return;
	}
	sys->print("t26 pipe %d %d\n", fds[0].fd, fds[1].fd);
	sys->sleep(100);
	k = sys->write(fds[1], array of byte "hi", 2);
	sys->print("t26 wrote %d\n", k);
	n = sys->read(fds[0], buf, len buf);
	sys->print("t26 read %d %s\n", n, string buf[0:n]);
	if(n != 2 || string buf[0:n] != "hi"){
		sys->print("t26 lost the pipe\n");
		return;
	}
	# ORCLOSE: the name goes away when the last descriptor closes.  A Dis
	# program has no close -- the collector closes the descriptor -- so
	# drop the reference and force a collection.
	fd = sys->create("/mnt/t26.orclose", Sys->ORDWR|Sys->ORCLOSE, 8r666);
	if(fd == nil){
		sys->print("t26 orclose create failed\n");
		return;
	}
	sys->write(fd, array of byte "x", 1);
	fd = nil;
	sys->sleep(100);
	(ok, st) = sys->stat("/mnt/t26.orclose");
	sys->print("t26 orclose stat %d %s\n", ok, st.name);
	if(ok < 0)
		sys->print("t26 done\n");
	else
		sys->print("t26 orclose still there\n");
}
