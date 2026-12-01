implement Test;
include "sys.m";
	sys: Sys;
include "draw.m";
Test: module { init: fn(nil: ref Draw->Context, nil: list of string); };

init(nil: ref Draw->Context, nil: list of string)
{
	keep: array of array of byte;
	temp: array of byte;
	ls: list of string;
	s: string;
	i, j, n, bad: int;

	sys = load Sys Sys->PATH;
	sys->print("t15 start\n");

	# Live, reachable objects the collector must not lose.
	keep = array[200] of array of byte;
	for(i = 0; i < len keep; i++) {
		keep[i] = array[1024] of byte;
		for(j = 0; j < 1024; j++)
			keep[i][j] = byte ((i+j) & 16rff);
	}
	for(i = 0; i < 200; i++)
		ls = string (i%10) :: ls;

	# Churn: allocate and drop a lot, so the collector runs.
	for(i = 0; i < 4000; i++) {
		temp = array[(i%64)*17+1] of byte;
		temp[0] = byte i;
		s = "churn";
		for(j = 0; j < i%5; j++)
			s += ".";
		n = len s;
	}

	# Everything kept must still be intact.
	bad = 0;
	for(i = 0; i < len keep; i++)
		for(j = 0; j < 1024; j += 97)
			if(int keep[i][j] != ((i+j) & 16rff))
				bad++;
	n = 0;
	for(; ls != nil; ls = tl ls)
		n += len hd ls;
	sys->print("t15 keep %d bad %d listlen %d\n", len keep, bad, n);
	sys->print("t15 done\n");
}
