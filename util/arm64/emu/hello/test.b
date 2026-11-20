implement Test;
include "sys.m";
	sys: Sys;
include "draw.m";
Test: module { init: fn(nil: ref Draw->Context, nil: list of string); };
init(nil: ref Draw->Context, nil: list of string)
{
	fd: ref Sys->FD;
	d: Sys->Dir;
	n: int;
	ok: int;
	buf: array of byte;

	sys = load Sys Sys->PATH;
	if(sys == nil) {
		sys->print("cannot load Sys\n");
		return;
	}
	fd = sys->open("/boot/rcmain", Sys->OREAD);
	if(fd == nil) {
		sys->print("open failed: %r\n");
		return;
	}
	buf = array[64] of byte;
	n = sys->read(fd, buf, len buf);
	if(n < 0) {
		sys->print("read failed: %r\n");
		return;
	}
	sys->print("read %d bytes: %s", n, string buf[0:n]);
	if(sys->seek(fd, big 0, Sys->SEEKSTART) < big 0)
		sys->print("seek failed: %r\n");
	(ok, d) = sys->fstat(fd);
	if(ok < 0)
		sys->print("fstat failed: %r\n");
	else
		sys->print("fstat: name %s length %bd\n", d.name, d.length);
	if(sys->write(sys->fildes(1), array of byte "write through Sys->write\n", 27) < 0)
		sys->print("write failed: %r\n");
}
