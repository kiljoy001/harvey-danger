implement Test;
include "sys.m";
	sys: Sys;
include "draw.m";
Test: module { init: fn(nil: ref Draw->Context, nil: list of string); };

send(c: chan of int)
{
	c <-= 42;
}

sends(c: chan of string)
{
	c <-= "hello";
}

init(nil: ref Draw->Context, nil: list of string)
{
	c: chan of int;
	cs: chan of string;
	n: int;
	s: string;

	sys = load Sys Sys->PATH;
	sys->print("t14 start\n");

	c = chan[1] of int;
	c <-= 7;
	n = <-c;
	sys->print("t14 buffered %d\n", n);

	c = chan[1] of int;
	c <-= 8;
	n = <-c;
	sys->print("t14 size1 %d\n", n);

	c = chan of int;
	spawn send(c);
	n = <-c;
	sys->print("t14 spawn %d\n", n);

	cs = chan[1] of string;
	cs <-= "hi";
	s = <-cs;
	sys->print("t14 chanstr %s\n", s);

	cs = chan of string;
	spawn sends(cs);
	s = <-cs;
	sys->print("t14 spawnstr %s\n", s);

	c = chan of int;
	spawn send(c);
	spawn send(c);
	n = <-c;
	n += <-c;
	sys->print("t14 two %d\n", n);
	sys->print("t14 done\n");
}
