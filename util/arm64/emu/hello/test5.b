implement Test;
include "sys.m";
	sys: Sys;
include "draw.m";
Test: module { init: fn(nil: ref Draw->Context, nil: list of string); };

init(nil: ref Draw->Context, nil: list of string)
{
	l: list of string;
	n, i: int;

	sys = load Sys Sys->PATH;
	sys->print("t5 start\n");
	(n, l) = sys->tokenize("one two three", " ");
	sys->print("t5 tokenize %d:", n);
	for(; l != nil; l = tl l)
		sys->print(" %s", hd l);
	sys->print("\n");
	sys->print("t5 done\n");
}
