/*
 * #P -- the platform bus for arm32.
 *
 * The unit table comes from the flattened device tree the loader passes in
 * r2 (sys/src/9/arm/l.S:46,57): QEMU builds it for -M virt, and on goyave it
 * is the Spreadtrum DTB the bootloader hands over (stock DTB model
 * "Spreadtrum SP7730G board", root compatible "sprd,scx35").  Each unit is a
 * directory named after its node with the facts a driver needs:
 *
 *	#P/enumerate		name compat base size irq class, one unit a line
 *	#P/<node>/compatible	first compatible string
 *	#P/<node>/class		uart, i2c, virtio, gic, timer, ... (fdt.h)
 *	#P/<node>/reg		first MMIO base
 *	#P/<node>/size		first MMIO window size
 *	#P/<node>/irq		GIC ID (SPI 32+n, PPI 16+n)
 *	#P/<node>/claim		open to claim; write the claimant name; close
 *				releases.  Exclusive, as on arm64 #P.
 *	#P/<node>/owner		"free", "held <name>" or "faulted"
 *	#P/<node>/packet	one raw touch packet per read (blocking); the
 *				kernel packet read is enqueued here
 *	#P/<node>/ctl		read: "free", "held <name>" or "faulted"
 *				write: "fault" (revokes the claim and leaves
 *				the unit enforcing until the next claim
 *				adopts it), "reset" (drop queued packets),
 *				"rearm" (no-op until the IRQ file model)
 *
 * The claim rules follow the arm64 platform bus (doc/drivers/platform-bus.md,
 * dtb-pdma bf4d8a514/fab97f366): the open file is the claim, not the name.
 * The faulted-unit rule follows dtb-pdma 93975ccc1: a fault revokes the
 * claim but the unit stays enforcing, and the next claim adopts it rather
 * than the unit being reset.  The arm32 port has no IOMMU yet, so only the
 * state machine is modelled; nothing sets faulted except a ctl write.
 *
 * The packet file carries the raw MIP transfer the kernel touch read
 * produces (harvey-goyave 6444a8ba8/dfb4337f1: info at R0=2/R1=0x10,
 * 1+event_size, continuation read, end read deasserts INT).  The ctl
 * "packet" source is build-only (ARM32TESTPNPPKT) and exists for the rc
 * test; the real touch read calls pnpqueue().
 *
 * No register access and no interrupt waiting here yet: those need the arm32
 * IRQ file model and the DMA arena (doc/boards/arm32-parity.md).
 */
#include "u.h"
#include "../port/lib.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"
#include "../port/error.h"
#include "fdt.h"

enum {
	Qdir,
	Qenumerate,
	Qunitcompat,
	Qunitclass,
	Qunitreg,
	Qunitsize,
	Qunitirq,
	Qunitclaim,
	Qunitowner,
	Qunitpacket,
	Qunitctl,
};

enum {
	Maxowner = 32,
};

typedef struct Pnpunit Pnpunit;
enum {
	Pktmax = 4,
	Pktlen = 64,
};

struct Pnpunit {
	char owner[Maxowner];
	int held;
	int faulted;
	u8 pkt[Pktmax][Pktlen];
	int pktlen[Pktmax];
	int pktn;
	Rendez pktrend;
};

static Pnpunit pnpunit[Maxfdtdev];

/*
 * The touch driver registers the two hardware actions the #P interface
 * exposes: re-arm the level-low GPIO interrupt (ctl "rearm"/"reset") and
 * report the GIC id plus the interrupt count (the irq file).  Keeping them
 * as hooks means #P still builds on boards without a touch controller.
 */
static void (*pnprearm)(void);
static int (*pnptouchirq)(int *);

static Dirtab pnpdir[] = {
	{".", {Qdir, 0, QTDIR}, 0, DMDIR | 0555},
	{"enumerate", {Qenumerate, 0, 0}, 0, 0444},
};

static Dirtab unitfiles[] = {
	{".", {Qdir, 0, QTDIR}, 0, DMDIR | 0555},
	{"compatible", {Qunitcompat, 0, 0}, 0, 0444},
	{"class", {Qunitclass, 0, 0}, 0, 0444},
	{"reg", {Qunitreg, 0, 0}, 0, 0444},
	{"size", {Qunitsize, 0, 0}, 0, 0444},
	{"irq", {Qunitirq, 0, 0}, 0, 0444},
	{"claim", {Qunitclaim, 0, 0}, 0, 0666},
	{"owner", {Qunitowner, 0, 0}, 0, 0444},
	{"packet", {Qunitpacket, 0, 0}, 0, 0444},
	{"ctl", {Qunitctl, 0, 0}, 0, 0666},
};

static void
unitdir(Chan *c, int k, Dir *dp)
{
	devdir(c, (Qid){Qdir, (u32)(k + 1), QTDIR},
		fdtinfo.dev[k].name, 0, eve, DMDIR | 0555, dp);
}

static int
pnpgen(Chan *c, char *name, Dirtab *tab, int ntab, int i, Dir *dp)
{
	int k;

	USED(tab);
	USED(ntab);
	if(c->qid.path == Qdir && (u32)c->qid.vers == 0){
		if(name != nil){
			/* Walk by name: the fixed entries first, then the units.
			 * devgen with a name scans the tab itself; passing an
			 * index with name=NULL would skip tab[0] and miss the
			 * last entry. */
			if(devgen(c, name, pnpdir, nelem(pnpdir), i, dp) == 1)
				return 1;
			for(k = 0; k < (int)fdtinfo.ndev; k++)
				if(strcmp(name, fdtinfo.dev[k].name) == 0){
					unitdir(c, k, dp);
					return 1;
				}
			return -1;
		}
		/* devgen skips the "." entry: the fixed files occupy
		 * indices 0..nelem(pnpdir)-2, the units follow. */
		if(i < (int)nelem(pnpdir) - 1)
			return devgen(c, nil, pnpdir, nelem(pnpdir), i, dp);
		i -= nelem(pnpdir) - 1;
		if(i < 0 || i >= (int)fdtinfo.ndev)
			return -1;
		unitdir(c, i, dp);
		return 1;
	}
	if((u32)c->qid.vers == 0 || (u32)c->qid.vers > fdtinfo.ndev)
		return -1;
	k = devgen(c, name, unitfiles, nelem(unitfiles), i, dp);
	if(k == 1)
		dp->qid.vers = c->qid.vers;
	return k;
}

static Chan *
pnpattach(char *spec)
{
	return devattach('P', spec);
}

static Walkqid *
pnpwalk(Chan *c, Chan *nc, char **name, int nname)
{
	return devwalk(c, nc, name, nname, unitfiles, nelem(unitfiles), pnpgen);
}

static i32
pnpstat(Chan *c, u8 *dp, i32 n)
{
	return devstat(c, dp, n, unitfiles, nelem(unitfiles), pnpgen);
}

static Chan *
pnpopen(Chan *c, int omode)
{
	u32 i;
	Chan *nc;
	Pnpunit *u;

	nc = devopen(c, omode, unitfiles, nelem(unitfiles), pnpgen);
	if((u32)c->qid.path != Qunitclaim)
		return nc;
	i = (u32)c->qid.vers;
	if(i == 0 || i > fdtinfo.ndev)
		error(Egreg);
	u = &pnpunit[i - 1];
	if(u->held)
		error("device already claimed");
	/*
	 * The open file is the claim (arm64 rule).  A faulted unit is
	 * adopted here: the new claim starts with the unit enforcing and
	 * owns it; the fault state is cleared only by this adoption.
	 */
	u->faulted = 0;
	u->held = 1;
	strncpy(u->owner, "claimant", Maxowner - 1);
	return nc;
}

static void
pnpclose(Chan *c)
{
	Pnpunit *u;
	u32 i;

	if((u32)c->qid.path != Qunitclaim)
		return;
	i = (u32)c->qid.vers;
	if(i == 0 || i > fdtinfo.ndev)
		return;
	u = &pnpunit[i - 1];
	wakeup(&u->pktrend);
	/* A faulted claim was already revoked; the unit stays enforcing. */
	if(u->held && !u->faulted){
		u->held = 0;
		u->owner[0] = 0;
	}
}

#ifdef ARM32TESTPNPPKT
static int
hexval(int c)
{
	if(c >= '0' && c <= '9')
		return c - '0';
	if(c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if(c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}
#endif

/* Queue one raw packet for the user driver.  The kernel touch read calls
 * this after the vendor transfer (info + 1+size, continuation); the ctl
 * "packet" command below is the build-only test source. */
int
pnpqueue(char *name, u8 *b, int n)
{
	Pnpunit *u;
	int i;

	if(name == 0 || b == 0 || n <= 0 || n > Pktlen)
		return -1;
	for(i = 0; i < fdtinfo.ndev; i++)
		if(strcmp(name, fdtinfo.dev[i].name) == 0)
			break;
	if(i == fdtinfo.ndev)
		return -1;
	u = &pnpunit[i];
	if(u->pktn >= Pktmax)
		return -1;
	memmove(u->pkt[u->pktn], b, n);
	u->pktlen[u->pktn] = n;
	u->pktn++;
	wakeup(&u->pktrend);
	return n;
}

/* The touch driver registers its hardware actions here. */
void
pnpsetrearm(void (*f)(void))
{
	pnprearm = f;
}

void
pnpsettouchirq(int (*f)(int *))
{
	pnptouchirq = f;
}

/* Queue by device-tree compatible string.  The touch node has no
 * "interrupts" property (its INT is a GPIO), so the GIC id cannot find it;
 * compatible "melfas,mms_ts" is the contract in input-plan.md. */
int
pnpqueuecompat(char *compat, u8 *b, int n)
{
	int i, clen;

	if(compat == 0 || b == 0 || n <= 0 || n > Pktlen)
		return -1;
	clen = strlen(compat);
	for(i = 0; i < fdtinfo.ndev; i++)
		if(strncmp(fdtinfo.dev[i].compat, compat, clen) == 0)
			return pnpqueue(fdtinfo.dev[i].name, b, n);
	return -1;
}

static int
pnpreadpkt(Pnpunit *u, void *va, i32 n, i64 off)
{
	char buf[Pktlen * 3 + 2];
	int i, p, len;

	for(;;){
		if(!u->held)
			error("device not claimed");
		if(u->pktn > 0)
			break;
		sleep(&u->pktrend, return0, nil);
	}
	len = u->pktlen[0];
	p = 0;
	for(i = 0; i < len; i++)
		p += snprint(buf + p, sizeof buf - p, i == 0 ? "%02x" : " %02x",
			u->pkt[0][i]);
	p += snprint(buf + p, sizeof buf - p, "\n");
	u->pktn--;
	for(i = 0; i < u->pktn; i++){
		memmove(u->pkt[i], u->pkt[i + 1], Pktlen);
		u->pktlen[i] = u->pktlen[i + 1];
	}
	return readstr(off, va, n, buf);
}

static char *
unittext(Chan *c)
{
	static char buf[160];
	Fdtdev *d;
	Pnpunit *u;
	u32 i;

	i = (u32)c->qid.vers;
	if(i == 0 || i > fdtinfo.ndev)
		error(Egreg);
	d = &fdtinfo.dev[i - 1];
	u = &pnpunit[i - 1];
	switch((u32)c->qid.path){
	case Qunitcompat:
		snprint(buf, sizeof buf, "%s\n", d->compat);
		break;
	case Qunitclass:
		snprint(buf, sizeof buf, "%s\n", fdtclassname(d->clas));
		break;
	case Qunitreg:
		snprint(buf, sizeof buf, "%#ux\n", d->base);
		break;
	case Qunitsize:
		snprint(buf, sizeof buf, "%#ux\n", d->size);
		break;
	case Qunitirq:
		if(pnptouchirq != nil &&
		   strcmp(d->compat, "melfas,mms_ts") == 0){
			int id, count;

			count = pnptouchirq(&id);
			snprint(buf, sizeof buf, "%d irqs %d\n", id, count);
		}else
			snprint(buf, sizeof buf, "%ud\n", d->irq);
		break;
	case Qunitowner:
		if(u->faulted)
			snprint(buf, sizeof buf, "faulted\n");
		else if(u->held)
			snprint(buf, sizeof buf, "%s\n", u->owner);
		else
			snprint(buf, sizeof buf, "free\n");
		break;
	case Qunitclaim:
	case Qunitctl:
		if(u->faulted)
			snprint(buf, sizeof buf, "faulted\n");
		else if(u->held)
			snprint(buf, sizeof buf, "held %s\n", u->owner);
		else
			snprint(buf, sizeof buf, "free\n");
		break;
	default:
		error(Egreg);
	}
	return buf;
}

static i32
pnpread(Chan *c, void *va, i32 n, i64 off)
{
	u32 i;
	char *s;

	switch((u32)c->qid.path){
	case Qdir:
		return devdirread(c, va, n, unitfiles, nelem(unitfiles),
			pnpgen);
	case Qenumerate:{
		/* One line per unit, read with offsets. */
		static char buf[4096];
		int p = 0;

		for(i = 0; i < fdtinfo.ndev && p < (int)sizeof buf - 1; i++){
			Fdtdev *d = &fdtinfo.dev[i];

			p += snprint(buf + p, sizeof buf - p,
				"%s %s %#ux %#ux %ud %s\n",
				d->name, d->compat, d->base, d->size,
				d->irq, fdtclassname(d->clas));
		}
		return readstr(off, va, n, buf);
	}
	case Qunitpacket:{
		u32 i = (u32)c->qid.vers;

		if(i == 0 || i > fdtinfo.ndev)
			error(Egreg);
		return pnpreadpkt(&pnpunit[i - 1], va, n, off);
	}
	case Qunitcompat:
	case Qunitclass:
	case Qunitreg:
	case Qunitsize:
	case Qunitirq:
	case Qunitowner:
	case Qunitclaim:
	case Qunitctl:
		s = unittext(c);
		return readstr(off, va, n, s);
	}
	error(Egreg);
	return -1;
}

static i32
pnpwrite(Chan *c, void *va, i32 n, i64 off)
{
	char buf[64], who[Maxowner];
	Pnpunit *u;
	u32 i;
	int j;

	USED(off);
	i = (u32)c->qid.vers;
	if(i == 0 || i > fdtinfo.ndev)
		error(Egreg);
	if(n <= 0 || n >= (int)sizeof buf)
		error(Ebadarg);
	u = &pnpunit[i - 1];
	memmove(buf, va, n);
	buf[n] = 0;

	switch((u32)c->qid.path){
	case Qunitclaim:
		/* The holder names itself; the name proves nothing on its own. */
		if(!u->held)
			error("device not claimed");
		for(j = 0; j < Maxowner - 1 && buf[j] != 0 &&
		    buf[j] != ' ' && buf[j] != '\n'; j++)
			who[j] = buf[j];
		who[j] = 0;
		if(who[0] == 0)
			error(Ebadarg);
		strncpy(u->owner, who, Maxowner - 1);
		return n;
	case Qunitctl:
		if(strncmp(buf, "reset", 5) == 0){
			if(!u->held)
				error("device not claimed");
			u->pktn = 0;
			if(pnprearm != nil)
				pnprearm();
			return n;
		}
		if(strncmp(buf, "rearm", 5) == 0){
			if(!u->held)
				error("device not claimed");
			if(pnprearm != nil)
				pnprearm();
			return n;
		}
#ifdef ARM32TESTPNPPKT
		if(strncmp(buf, "packet", 6) == 0){
			u8 pkt[Pktlen];
			char *p = buf + 6;
			int len = 0, hi, lo;

			if(!u->held)
				error("device not claimed");
			while(*p == ' ' || *p == '\t')
				p++;
			while(*p){
				while(*p == ' ' || *p == '\t')
					p++;
				if(*p == 0 || *p == '\n')
					break;
				hi = hexval(*p++);
				lo = hexval(*p++);
				if(hi < 0 || lo < 0 || len >= Pktlen)
					error(Ebadarg);
				pkt[len++] = (hi << 4) | lo;
			}
			if(len == 0 || u->pktn >= Pktmax)
				error(Ebadarg);
			memmove(u->pkt[u->pktn], pkt, len);
			u->pktlen[u->pktn] = len;
			u->pktn++;
			wakeup(&u->pktrend);
			return n;
		}
#endif
		if(strncmp(buf, "fault", 5) == 0){
			/* dtb-pdma 93975ccc1: revoke the claim, stay enforcing. */
			if(!u->held)
				error("device not claimed");
			u->held = 0;
			u->owner[0] = 0;
			u->faulted = 1;
			return n;
		}
		error(Ebadarg);
	}
	error(Egreg);
	return -1;
}

Dev pnpdevtab = {
	'P',
	"pnp",

	devreset,
	devinit,
	devshutdown,
	pnpattach,
	pnpwalk,
	pnpstat,
	pnpopen,
	devcreate,
	pnpclose,
	pnpread,
	devbread,
	pnpwrite,
	devbwrite,
	devremove,
	devwstat,
};
