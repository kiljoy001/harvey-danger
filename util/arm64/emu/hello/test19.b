implement Test;
include "sys.m";
	sys: Sys;
include "draw.m";
Test: module { init: fn(nil: ref Draw->Context, nil: list of string); };

classify(s: string): int
{
	case s {
	"alpha" => return 1;
	"beta" or "gamma" => return 2;
	* => return 0;
	}
}

bign(n: big): int
{
	if(n == big 1000000000000)
		sys->print("t19 eq 1e12\n");
	if(n == big 2000000000000)
		sys->print("t19 eq 2e12\n");
	case n {
	big 1000 => return 5;
	big 1000000000000 => return 1;
	big 2000000000000 => return 2;
	* => return 0;
	}
}

small(n: int): int
{
	case n {
	1 or 2 or 3 => return 1;
	10 => return 2;
	* => return 0;
	}
}

init(nil: ref Draw->Context, nil: list of string)
{
	words := array[] of {"alpha", "beta", "gamma", "delta", "epsilon"};
	i: int;

	sys = load Sys Sys->PATH;
	sys->print("t19 start\n");
	for(i = 0; i < len words; i++)
		sys->print("t19 %s -> %d\n", words[i], classify(words[i]));
	sys->print("t19 big %d %d %d %d\n",
		bign(big 1000000000000), bign(big 2000000000000),
		bign(big 1), bign(big 1000));
	sys->print("t19 int %d %d %d\n", small(2), small(10), small(7));
	sys->print("t19 done\n");
}
