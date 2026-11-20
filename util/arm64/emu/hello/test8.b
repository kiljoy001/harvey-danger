implement Test;
include "sys.m";
	sys: Sys;
include "draw.m";
Test: module { init: fn(nil: ref Draw->Context, nil: list of string); };

init(nil: ref Draw->Context, nil: list of string)
{
	fd: ref Sys->FD;
	dd: array of Sys->Dir;
	d: Sys->Dir;
	l: list of string;
	s: string;
	buf: array of byte;
	n, ok, i: int;

	sys = load Sys Sys->PATH;
	sys->print("t8 start\n");
	fd = sys->open("/boot", Sys->OREAD);
	(n, dd) = sys->dirread(fd);
	sys->print("t8 dirread %d\n", n);
	(ok, d) = sys->stat("/boot/rcmain");
	sys->print("t8 stat %d\n", ok);
	(ok, d) = sys->fstat(fd);
	sys->print("t8 fstat %d\n", ok);
	(ok, s) = sys->fversion(fd, 8192, "9P2000");
	sys->print("t8 fversion %d\n", ok);
	s = sys->fd2path(fd);
	sys->print("t8 fd2path %d\n", s != nil);
	sys->print("t8 iounit %d\n", sys->iounit(fd));
	sys->print("t8 dup %d\n", sys->dup(1, -1));
	fd = sys->open("/boot/rcmain", Sys->OREAD);
	buf = array[16] of byte;
	sys->print("t8 pread %d\n", sys->pread(fd, buf, len buf, big 0));
	(n, l) = sys->tokenize("one two three", " ");
	sys->print("t8 tokenize %d\n", n);
	for(; l != nil; l = tl l)
		;
	buf = array of byte "Hello";
	(ok, n, i) = sys->byte2char(buf, 0);
	sys->print("t8 byte2char %d\n", ok);
	buf = array[8] of byte;
	sys->print("t8 char2byte %d\n", sys->char2byte(16r00e9, buf, 0));
	sys->print("t8 done\n");
}
