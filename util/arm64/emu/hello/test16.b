implement Test;
include "sys.m";
	sys: Sys;
include "draw.m";
Test: module { init: fn(nil: ref Draw->Context, nil: list of string); };

send(c: chan of int)
{
	c <-= 42;
}

recv(c: chan of int)
{
	sys->print("t16 got %d\n", <-c);
}

init(nil: ref Draw->Context, nil: list of string)
{
	c, d: chan of int;
	cs: chan of string;
	v: int;
	s: string;

	sys = load Sys Sys->PATH;
	sys->print("t16 start\n");

	# a ready receive
	c = chan[1] of int;
	c <-= 5;
	alt {
	v = <-c =>
		sys->print("t16 recv %d\n", v);
	}

	# two arms, one ready
	c = chan[1] of int;
	d = chan[1] of int;
	d <-= 6;
	alt {
	v = <-c =>
		sys->print("t16 arm1 %d\n", v);
	v = <-d =>
		sys->print("t16 arm2 %d\n", v);
	}

	# blocks until the spawned sender runs
	c = chan of int;
	spawn send(c);
	alt {
	v = <-c =>
		sys->print("t16 wait %d\n", v);
	}

	# nothing ready: the wildcard arm
	c = chan of int;
	alt {
	v = <-c =>
		sys->print("t16 none %d\n", v);
	* =>
		sys->print("t16 none wild\n");
	}

	# a send arm, with a spawned receiver
	c = chan of int;
	spawn recv(c);
	alt {
	c <-= 9 =>
		sys->print("t16 sent 9\n");
	}

	# a reference value through alt
	cs = chan[1] of string;
	cs <-= "viaalt";
	alt {
	s = <-cs =>
		sys->print("t16 str %s\n", s);
	}
	sys->print("t16 done\n");
}
