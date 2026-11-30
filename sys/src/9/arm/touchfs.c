/*
 * Minimal touch/mouse front end for the arm32 port.
 *
 * The shared devmouse needs the draw/screen layer, which the arm port does
 * not have.  This device keeps the /dev/mouse read format ("m x y b msec ")
 * and adds a raw text source for bring-up.  A future touch driver calls
 * touchinject(); the ARM32TESTINPUT build supplies synthetic events on
 * demand when a test reader opens the device.
 */
#include "u.h"
#include "../port/lib.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"
#include "../port/error.h"

enum {
	Qdir,
	Qtouchfile,
	Qmousefile,
};

static Dirtab touchdir[] = {
	{".", {Qdir, 0, QTDIR}, 0, DMDIR | 0555},
	{"touch", {Qtouchfile, 0, 0}, 0, 0666},
};

static Dirtab mousedir[] = {
	{".", {Qdir, 0, QTDIR}, 0, DMDIR | 0555},
	{"mouse", {Qmousefile, 0, 0}, 0, 0666},
};

static Queue *rawq;
static Queue *mouseq;

void
touchinject(int id, int x, int y, int down)
{
	char buf[64];
	int n, msec;

	if(rawq == nil)
		return;
	n = snprint(buf, sizeof buf, "%d %d %d %d\n", id, x, y, down);
	qproduce(rawq, buf, n);
	if(mouseq != nil){
		msec = machp()->ticks;
		n = snprint(buf, sizeof buf, "m%11d %11d %11d %11d ",
			x, y, down ? 1 : 0, msec);
		qproduce(mouseq, buf, n);
	}
}

#ifdef ARM32TESTINPUT
static int teststep;

static void
testnext(void)
{
	switch(teststep++ % 6){
	case 0:
		touchinject(0, 100, 100, 1);
		break;
	case 1:
		touchinject(0, 200, 150, 1);
		break;
	case 2:
		touchinject(0, 300, 200, 1);
		break;
	case 3:
		touchinject(0, 300, 200, 0);
		break;
	case 4:
		touchinject(1, 400, 250, 1);
		break;
	case 5:
		touchinject(1, 400, 250, 0);
		break;
	}
}
#endif

static void
touchinit(void)
{
	if(rawq != nil)
		return;
	rawq = qopen(4096, 0, nil, nil);
	mouseq = qopen(4096, 0, nil, nil);
	if(rawq == nil || mouseq == nil)
		panic("touchinit: no queue");
}

static void
touchreset(void)
{
}

static Chan *
touchattach(char *spec)
{
	return devattach('t', spec);
}

static Chan *
mouseattach(char *spec)
{
	return devattach('m', spec);
}

static int
touchgen(Chan *c, char *name, Dirtab *tab, int ntab, int i, Dir *dp)
{
	return devgen(c, name, tab, ntab, i, dp);
}

static Walkqid *
touchwalk(Chan *c, Chan *nc, char **name, int nname)
{
	return devwalk(c, nc, name, nname, touchdir, nelem(touchdir), touchgen);
}

static Walkqid *
mousewalk(Chan *c, Chan *nc, char **name, int nname)
{
	return devwalk(c, nc, name, nname, mousedir, nelem(mousedir), touchgen);
}

static i32
touchstat(Chan *c, u8 *dp, i32 n)
{
	return devstat(c, dp, n, touchdir, nelem(touchdir), touchgen);
}

static i32
mousestat(Chan *c, u8 *dp, i32 n)
{
	return devstat(c, dp, n, mousedir, nelem(mousedir), touchgen);
}

static Chan *
touchopen(Chan *c, int omode)
{
	return devopen(c, omode, touchdir, nelem(touchdir), touchgen);
}

static Chan *
mouseopen(Chan *c, int omode)
{
	return devopen(c, omode, mousedir, nelem(mousedir), touchgen);
}

static void
touchclose(Chan *c)
{
	USED(c);
}

static i32
touchread(Chan *c, void *va, i32 n, i64 off)
{
	USED(off);
	switch((u32)c->qid.path){
	case Qdir:
		return devdirread(c, va, n, touchdir, nelem(touchdir), touchgen);
	case Qtouchfile:
#ifdef ARM32TESTINPUT
		if(qlen(rawq) == 0)
			testnext();
#endif
		return qread(rawq, va, n);
	}
	error(Egreg);
	return -1;
}

static i32
mouseread(Chan *c, void *va, i32 n, i64 off)
{
	USED(off);
	switch((u32)c->qid.path){
	case Qdir:
		return devdirread(c, va, n, mousedir, nelem(mousedir), touchgen);
	case Qmousefile:
#ifdef ARM32TESTINPUT
		if(qlen(mouseq) == 0)
			testnext();
#endif
		return qread(mouseq, va, n);
	}
	error(Egreg);
	return -1;
}

static i32
touchwrite(Chan *c, void *va, i32 n, i64 off)
{
	USED(c);
	USED(va);
	USED(n);
	USED(off);
	error(Egreg);
	return -1;
}

Dev touchdevtab = {
	.dc = 't',
	.name = "touch",

	.reset = touchreset,
	.init = touchinit,
	.shutdown = devshutdown,
	.attach = touchattach,
	.walk = touchwalk,
	.stat = touchstat,
	.open = touchopen,
	.create = devcreate,
	.close = touchclose,
	.read = touchread,
	.bread = devbread,
	.write = touchwrite,
	.bwrite = devbwrite,
	.remove = devremove,
	.wstat = devwstat,
};

Dev touchmousedevtab = {
	.dc = 'm',
	.name = "mouse",

	.reset = touchreset,
	.init = devinit,
	.shutdown = devshutdown,
	.attach = mouseattach,
	.walk = mousewalk,
	.stat = mousestat,
	.open = mouseopen,
	.create = devcreate,
	.close = touchclose,
	.read = mouseread,
	.bread = devbread,
	.write = touchwrite,
	.bwrite = devbwrite,
	.remove = devremove,
	.wstat = devwstat,
};
