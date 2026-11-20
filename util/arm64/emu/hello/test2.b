implement Test;
include "sys.m";
	sys: Sys;
include "draw.m";
Test: module { init: fn(nil: ref Draw->Context, nil: list of string); };

init(nil: ref Draw->Context, nil: list of string)
{
	fd, fd2: ref Sys->FD;
	d: Sys->Dir;
	dd: array of Sys->Dir;
	n, ok, i, j: int;
	buf: array of byte;
	l: list of string;
	s: string;

	sys = load Sys Sys->PATH;

	fd = sys->open("/boot", Sys->OREAD);
	if(fd == nil)
		sys->print("dir open failed\n");
	else {
		(n, dd) = sys->dirread(fd);
		if(n < 0)
			sys->print("dirread failed: %r\n");
		else {
			sys->print("dirread %d:\n", n);
			for(i = 0; i < n; i++)
				sys->print(" %s %bd\n", dd[i].name, dd[i].length);
		}
	}

	(ok, d) = sys->stat("/boot/rcmain");
	if(ok < 0)
		sys->print("stat failed: %r\n");
	else
		sys->print("stat %s %bd\n", d.name, d.length);

	(ok, d) = sys->fstat(fd);
	sys->print("fstat %d %s\n", ok, d.name);

	(ok, s) = sys->fversion(fd, 8192, "9P2000");
	if(ok < 0)
		sys->print("fversion failed: %r\n");
	else
		sys->print("fversion %d %s\n", ok, s);

	s = sys->fd2path(fd);
	if(s == nil)
		sys->print("fd2path failed: %r\n");
	else
		sys->print("fd2path %s\n", s);
	ok = sys->iounit(fd);
	sys->print("iounit %d\n", ok);
	ok = sys->dup(1, -1);
	sys->print("dup %d\n", ok);

	fd2 = sys->open("/boot/rcmain", Sys->OREAD);
	if(fd2 == nil)
		sys->print("open rcmain failed\n");
	else {
		buf = array[16] of byte;
		n = sys->pread(fd2, buf, len buf, big 0);
		if(n < 0)
			sys->print("pread failed: %r\n");
		else
			sys->print("pread %d: %s\n", n, string buf[0:n]);
	}

	(n, l) = sys->tokenize("alpha beta gamma", " ");
	sys->print("tokenize %d:", n);
	for(; l != nil; l = tl l)
		sys->print(" %s", hd l);
	sys->print("\n");

	buf = array of byte "Hello";
	(ok, n, i) = sys->byte2char(buf, len buf);
	sys->print("byte2char %d %d %d\n", ok, n, i);
	buf = array[4] of byte;
	sys->print("char2byte %d\n", sys->char2byte(16r00e9, buf, len buf));
	sys->print("utfbytes %d\n", sys->utfbytes(array of byte "Hello", 5));

	sys->print("millisec %d\n", sys->millisec());
	sys->sleep(20);
	sys->werrstr("a test error");
	sys->print("werrstr: %r\n");

	sys->print("chdir %d\n", sys->chdir("/boot"));
}
