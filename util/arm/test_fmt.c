/*
 * Host test for the Plan 9 fmt quote path.  The arm32 debug boot caught
 * fmtquote.c:116 (me = sin + q->nbytesin) with sin == NULL on the %Q
 * (Rune) path; this calls the same paths with NULL and length cases.
 */
#include <u.h>
#include <libc.h>
#include "fmtdef.h"

/* No float formats in this test; keep the fmt table linkable without
 * pulling in fltfmt's isNaN/isInf/_ctype. */
int
_efgfmt(Fmt *f)
{
	(void)f;
	return -1;
}

static void
say(char *s)
{
	write(2, s, strlen(s));
}

void	quotefmtinstall(void);
void	lock(Lock*);
void	unlock(Lock*);
void	rerrstr(char*, uint);

/* Plan 9 libc shims for the host link. */
void
lock(Lock *l)
{
	(void)l;
}

void
unlock(Lock *l)
{
	(void)l;
}

void
rerrstr(char *buf, uint n)
{
	if(n > 0)
		buf[0] = 0;
}

static int fails;

static void
check(char *what, char *got, char *want)
{
	USED(what);
	if(strcmp(got, want) != 0){
		say("FAIL: quote output mismatch\n");
		fails++;
	}
}

int
main(void)
{
	char buf[128];
	Rune r24[] = {
		'a','b','c','d','e','f','g','h','i','j','k','l',
		'm','n','o','p','q','r','s','t','u','v','w',' ',0
	};
	char s24[] = "abcdefghijklmnopqrstuvw x";

	quotefmtinstall();

	/* %Q on a 24-byte Rune string that needs quotes: sin == nil,
	 * q->nbytesin == 24 (0x18). */
	if(snprint(buf, sizeof buf, "%Q", r24) < 0)
		fails++;
	if(strcmp(buf, "'abcdefghijklmnopqrstuvw '") != 0){
		say("FAIL: %Q quote\n");
		fails++;
	}

	/* %q on the same bytes: rin == nil, q->nrunesin > 0. */
	if(snprint(buf, sizeof buf, "%q", s24) < 0)
		fails++;
	if(strcmp(buf, "'abcdefghijklmnopqrstuvw x'") != 0){
		say("FAIL: %q quote\n");
		fails++;
	}

	/* NULL inputs: handled before qstrfmt. */
	if(snprint(buf, sizeof buf, "%q", (char*)0) < 0)
		fails++;
	check("%q nil", buf, "<nil>");
	if(snprint(buf, sizeof buf, "%Q", (Rune*)0) < 0)
		fails++;
	check("%Q nil", buf, "<nil>");

	/* No-quote path, both forms. */
	if(snprint(buf, sizeof buf, "%q", "abc") < 0)
		fails++;
	check("%q plain", buf, "abc");
	if(snprint(buf, sizeof buf, "%Q", r24) < 0)
		fails++;
	/* r24 has a space, so this is the quoted path above; plain Rune: */
	{
		Rune rp[] = {'a','b','c',0};

		if(snprint(buf, sizeof buf, "%Q", rp) < 0)
			fails++;
		check("%Q plain", buf, "abc");
	}

	if(fails){
		say("fmt cases FAILED\n");
		return 1;
	}
	say("all fmt quote cases PASS\n");
	return 0;
}
