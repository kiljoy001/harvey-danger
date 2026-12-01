implement Test;
include "sys.m";
	sys: Sys;
include "draw.m";
Test: module { init: fn(nil: ref Draw->Context, nil: list of string); };

init(nil: ref Draw->Context, nil: list of string)
{
	fd: ref Sys->FD;
	dd: array of Sys->Dir;
	s: string;
	buf: array of byte;
	n, ok: int;

	sys = load Sys Sys->PATH;
	sys->print("t10 start\n");
	fd = sys->open("/boot", Sys->OREAD);
	(n, dd) = sys->dirread(fd);
	sys->print("t10 dirread %d\n", n);
	(ok, s) = sys->fversion(fd, 8192, "9P2000");
	sys->print("t10 fversion %d\n", ok);
	s = sys->fd2path(fd);
	sys->print("t10 fd2path %d\n", s != nil);
	sys->print("t10 iounit %d\n", sys->iounit(fd));
	sys->print("t10 dup %d\n", sys->dup(1, -1));
	fd = sys->open("/boot/rcmain", Sys->OREAD);
	buf = array[16] of byte;
	sys->print("t10 pread %d\n", sys->pread(fd, buf, len buf, big 0));
	buf = array of byte "Hello";
	(ok, n, n) = sys->byte2char(buf, 0);
	sys->print("t10 byte2char %d\n", ok);
	buf = array[8] of byte;
	sys->print("t10 char2byte %d\n", sys->char2byte(16r00e9, buf, 0));
	sys->print("t10 done\n");
}
