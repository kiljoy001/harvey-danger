#include <u.h>
#include <libc.h>
#include "dom.h"

/*
 * Browser end of the page channel, for the framing tests.
 *
 * It posts one end of a bidirectional pipe at /srv/dompeer and plays
 * the browser: reads the JS side's sync and DOM batch, verifies every
 * header, checksum, sequence and payload, then sends a sync, a query
 * reply and an event back.  The JS side replies with an ack carrying
 * its credit.  Prints PASS if all of it holds.
 *
 * Modes:
 *   default  immediate replies, split first frame, then one event
 *   block    delay the first replies, then a second event after the
 *            page has started its pump
 *   reset    loop over page sessions, replying to each sync/batch
 */

enum {
	Bufsz = 1<<20,
};

static int fd;
static uchar buf[Bufsz];
static int nbuf;
static int pos;
static ulong lastid;
static int failed;
static int block;
static int reset;
static int batchdone;

static void
fail(char *fmt, ...)
{
	va_list a;
	char msg[256];

	va_start(a, fmt);
	vseprint(msg, msg+sizeof msg, fmt, a);
	va_end(a);
	print("FAIL %s\n", msg);
	failed = 1;
}

static int
fill(void)
{
	int n;

	if(pos > 0){
		memmove(buf, buf+pos, nbuf-pos);
		nbuf -= pos;
		pos = 0;
	}
	if(nbuf == Bufsz){
		fail("frame larger than %d", Bufsz);
		return -1;
	}
	n = read(fd, buf+nbuf, Bufsz-nbuf);
	if(n <= 0)
		return -1;
	nbuf += n;
	return n;
}

static uchar*
nextmsg(int *len)
{
	uchar *m;
	int n;

	for(;;){
		if(nbuf - pos < DomHdr){
			if(fill() < 0)
				return nil;
			continue;
		}
		m = buf+pos;
		n = Domlen(m);
		if(n < DomHdr || n > DomMax){
			fail("bad length %d", n);
			return nil;
		}
		if(nbuf - pos < n){
			if(fill() < 0)
				return nil;
			continue;
		}
		*len = n;
		pos += n;
		return m;
	}
}

static int
checkhdr(uchar *m, int n)
{
	if(!domcheck(m, n)){
		fail("checksum/len type %c len %d", Domtype(m), n);
		return 0;
	}
	if(Domid(m) != lastid+1){
		fail("sequence %lud, want %lud", Domid(m), lastid+1);
		return 0;
	}
	lastid = Domid(m);
	return 1;
}

static int
mkmsg(uchar *o, int type, int plen, ulong id, ulong ack, int spec)
{
	int n;

	n = DomHdr + plen;
	memset(o, 0, n);
	Domput2(o+2, n);
	o[4] = type;
	o[5] = spec;
	Domput4(o+10, id);
	Domput4(o+14, ack);
	return n;
}

static void
readone(uchar *m, int len)
{
	uchar *p;
	int n, vlen;

	p = m + DomHdr;
	switch(Domtype(m)){
	case DomCreate:
		if(len < DomHdr+6){
			fail("short create");
			return;
		}
		n = Domget2(p+4);
		if(len != DomHdr+6+n){
			fail("create length %d", len);
			return;
		}
		print("ok    create %lud %.*s\n", Domget4(p), n, p+6);
		break;
	case DomAppend:
		if(len != DomHdr+8){
			fail("append length %d", len);
			return;
		}
		print("ok    append %lud %lud\n", Domget4(p), Domget4(p+4));
		break;
	case DomAttr:
		if(len < DomHdr+6){
			fail("short attr");
			return;
		}
		n = Domget2(p+4);
		if(len < DomHdr+6+n+2){
			fail("short attr value");
			return;
		}
		vlen = Domget2(p+6+n);
		if(len != DomHdr+6+n+2+vlen){
			fail("attr length %d", len);
			return;
		}
		print("ok    attr %lud %.*s=%.*s\n", Domget4(p), n, p+6,
		    vlen, p+8+n);
		break;
	case DomText:
		if(len < DomHdr+7){
			fail("short text");
			return;
		}
		n = Domget2(p+5);
		if(len != DomHdr+7+n){
			fail("text length %d", len);
			return;
		}
		print("ok    text %lud %.*s\n", Domget4(p), n, p+7);
		break;
	case DomPresent:
		if(len != DomHdr+2){
			fail("present length %d", len);
			return;
		}
		n = Domget2(p);
		if(n != 0){
			fail("present damage %d", n);
			return;
		}
		print("ok    present\n");
		batchdone = 1;
		break;
	default:
		fail("unexpected type %c", Domtype(m));
		break;
	}
}

static void
readbatch(void)
{
	uchar *m;
	int len;

	batchdone = 0;
	while(!batchdone){
		m = nextmsg(&len);
		if(m == nil){
			fail("batch ended early");
			return;
		}
		if(!checkhdr(m, len))
			return;
		readone(m, len);
		if(failed)
			return;
	}
}

static int
sendreplies(int split)
{
	uchar out[4096], *p;
	int o, q, e, n;

	o = mkmsg(out, DomSync, 10, 1, lastid, DomFlow);
	p = out+DomHdr;
	p[0] = DomVersion;
	p[1] = 0;
	Domput2(p+2, 16384);
	Domput2(p+4, DomWindow);
	Domput4(p+6, DomCredit);
	domseal(out, o);

	q = mkmsg(out+o, DomReplyMsg, 9, 2, lastid, 0);
	p = out+o+DomHdr;
	Domput4(p, 1);
	p[4] = 0;
	Domput2(p+5, 2);
	memmove(p+7, "ok", 2);
	domseal(out+o, q);

	e = mkmsg(out+o+q, DomEvent, 15, 3, lastid, 0);
	p = out+o+q+DomHdr;
	Domput4(p, 2);
	Domput2(p+4, 1);
	Domput4(p+6, 7);
	Domput2(p+10, 10);
	Domput2(p+12, 20);
	p[14] = 1;
	domseal(out+o+q, e);

	n = o+q+e;
	if(split){
		/* The reader must reassemble by illen, not assume one
		 * read is one frame. */
		if(write(fd, out, 10) != 10)
			return -1;
		sleep(20);
		if(write(fd, out+10, n-10) != n-10)
			return -1;
	}else if(write(fd, out, n) != n)
		return -1;
	return 0;
}

void
main(int argc, char **argv)
{
	uchar *m, *p, out[4096];
	int len, n, fds[2], post, e, runs;
	ulong credit;

	block = argc > 1 && strcmp(argv[1], "block") == 0;
	reset = argc > 1 && strcmp(argv[1], "reset") == 0;
	if(pipe(fds) < 0)
		sysfatal("pipe: %r");
	fd = fds[0];
	post = create("/srv/dompeer", OWRITE, 0600);
	if(post < 0)
		sysfatal("create /srv/dompeer: %r");
	n = snprint((char*)out, sizeof out, "%d", fds[1]);
	if(write(post, out, n) != n)
		sysfatal("post: %r");
	close(post);
	close(fds[1]);	/* the /srv entry holds the channel end */

	m = nextmsg(&len);
	if(m == nil || Domtype(m) != DomSync){
		fail("missing sync");
		goto done;
	}
	if(!checkhdr(m, len))
		goto done;
	p = m+DomHdr;
	if(len != DomHdr+10){
		fail("sync length %d", len);
		goto done;
	}
	print("ok    sync v%d flow=%d win=%d credit=%lud\n", p[0],
	    (Domspec(m)&DomFlow) != 0, Domget2(p+4), Domget4(p+6));
	if(p[0] != DomVersion)
		fail("version %d", p[0]);

	if(reset){
		runs = 0;
		for(;;){
			if(Domtype(m) != DomSync || Domid(m) != 1){
				fail("bad session sync");
				break;
			}
			lastid = 0;
			if(!checkhdr(m, len))
				break;
			readbatch();
			if(failed)
				break;
			if(sendreplies(0) < 0){
				fail("write replies: %r");
				break;
			}
			print("ok    session %d replies\n", ++runs);
			m = nextmsg(&len);
			if(m == nil)
				break;
		}
		if(!failed)
			print("ok    %d sessions\n", runs);
		goto done;
	}

	readbatch();
	if(failed)
		goto done;

	/* Blocking mode delays the first reply so the page side can show
	 * that a blocking read stops its timers. */
	if(block)
		sleep(400);

	if(sendreplies(1) < 0){
		fail("write replies: %r");
		goto done;
	}
	print("ok    sent sync, reply, event (split frame)\n");

	if(block){
		sleep(400);
		e = mkmsg(out, DomEvent, 15, 4, lastid, 0);
		p = out+DomHdr;
		Domput4(p, 3);
		Domput2(p+4, 2);
		Domput4(p+6, 8);
		Domput2(p+10, 30);
		Domput2(p+12, 40);
		p[14] = 1;
		domseal(out, e);
		if(write(fd, out, e) != e){
			fail("write second event: %r");
			goto done;
		}
		print("ok    sent second event\n");
	}

	m = nextmsg(&len);
	if(m == nil || Domtype(m) != DomAck){
		fail("missing ack");
		goto done;
	}
	if(!checkhdr(m, len))
		goto done;
	if(Domack(m) != (ulong)(block ? 4 : 3)){
		fail("ack %lud, want %d", Domack(m), block ? 4 : 3);
		goto done;
	}
	if(len != DomHdr+4){
		fail("ack length %d", len);
		goto done;
	}
	credit = Domget4(m+DomHdr);
	if(credit == 0)
		fail("zero credit");
	else
		print("ok    ack %lud credit %lud\n", Domack(m), credit);

	/* Keep the pipe open while the page closes its pumped handle, so
	 * the reader is stopped from a blocked read rather than EOF. */
	if(block)
		sleep(500);

done:
	if(failed){
		print("result FAIL\n");
		exits("fail");
	}
	print("result PASS\n");
	exits(nil);
}
