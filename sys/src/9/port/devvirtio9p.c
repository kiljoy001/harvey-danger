/*
 * devvirtio9p.c - virtio 1.0 9P transport (#9)
 * Ported from Halatha (extras/9legacy/kernel/devvirtio9p.c).
 * Pure 9P2000 end to end over virtqueue descriptor chains.
 *
 * Mount contract:
 *     bind -a '#9' /dev
 *     mount -c '#9/0' /n/host
 */

#include "u.h"
#include "../port/lib.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"
#ifdef __aarch64__
#include "fdt.h"
#else
#include "io.h"
#endif
#include "../port/error.h"
#include "virtio9p_core.h"
#include "virtio10.h"

typedef struct Vconfig Vconfig;
typedef struct Vring Vring;
typedef struct Vdesc Vdesc;
typedef struct Vused Vused;
typedef struct Vqueue Vqueue;
typedef struct V9cfg V9cfg;
typedef struct Slot Slot;
typedef struct Fid Fid;
typedef struct Ctlr Ctlr;

enum {
	Typ9p       = 9,        /* VirtIO device type for 9P */

	/* Status bits */
	Acknowledge = 1,
	Driver      = 2,
	DriverOk    = 4,
	FeaturesOk  = 8,
	Failed      = 0x80,

	/* Descriptor flags */
	Next        = 1,
	Write       = 2,

	VringSize   = 4,

	Fmounttag   = 1,        /* 9P device feature bit 0: config carries mount tag */

	Msize       = IOHDRSZ + 64*1024,
	Maxslot     = 64,       /* cap on outstanding RPCs per device */
};

#ifndef __aarch64__
struct Vconfig {                /* common configuration (cap type 1) */
	u32 devfeatsel;
	u32 devfeat;
	u32 drvfeatsel;
	u32 drvfeat;

	u16 msixcfg;
	u16 nqueues;

	u8  status;
	u8  cfggen;
	u16 queuesel;

	u16 queuesize;
	u16 queuemsixvect;

	u16 queueenable;
	u16 queuenotifyoff;

	u64 queuedesc;
	u64 queueavail;
	u64 queueused;
};
#endif

struct V9cfg {                  /* device configuration (cap type 4) */
	u16 taglen;
	/* u8 tag[taglen] follows */
};

struct Vring {
	u16 flags;
	u16 idx;
};

struct Vdesc {
	u64 addr;
	u32 len;
	u16 flags;
	u16 next;
};

struct Vused {
	u32 id;
	u32 len;
};

struct Vqueue {
	Lock   l;

	int    idx;
	int    size;

	int    free;            /* descriptor free list head */
	int    nfree;

	void   *notify;

	Vdesc  *desc;

	Vring  *avail;
	u16    *availent;
	u16    *availevent;

	Vring  *used;
	Vused  *usedent;
	u16    *usedevent;
	u16    lastused;

	void   *rock[];         /* head index -> Slot* in flight */
};

struct Fid {
	u32	fid;
	int	isdir;
	Fid	*next;
};

struct Slot {
	u8     *out;            /* device-readable: T-message */
	u8     *in;             /* device-writable: R-message */
	u32    inlen;           /* bytes written by device */
	u32    rp;              /* read-serve offset within in */
	int    op;
	u32    fid;
	u32    newfid;
	int    hasfid;
	int    decoded;         /* reply already turned back into 9P2000 */
	Slot   *next;           /* free list / done FIFO link */
};

struct Ctlr {
#ifdef __aarch64__
	volatile u8 *mmio;
	int version;
#else
	Pcidev  *pci;
	Vio     cfg;
	Vio     isr;
	Vio     notify;
	u32     notifyoffmult;
#endif
	u32     feat[2];

	Vqueue  *vq;            /* single request queue */
	char    tag[64];        /* mount tag */

	Slot    *slot;
	int     nslot;
	Slot    *sfree;
	Slot    *donehd;
	Slot    *donetl;
	Slot    *cur;

	Rendez  rwait;          /* read waits for completed reply */
	Rendez  wwait;          /* write waits for free slot */

	int     started;
	int     failed;
	int     unix;           /* server agreed to 9P2000.u */
	Fid     *fidtab[32];    /* which fids are directories */
	Lock    fidlk;
	Ref     inuse;

	Ctlr    *next;
};

static Ctlr *ctlrs;
static int  probed;

#ifndef __aarch64__
static void v9interrupt(Ureg*, void*);
#endif

static Vqueue*
mkvqueue(int size)
{
	Vqueue *q;
	u8 *p;
	usize bytes;
	int i;

	bytes = PGROUND(sizeof(Vdesc) * size +
			VringSize +
			sizeof(u16) * size +
			sizeof(u16)) +
		PGROUND(VringSize +
			sizeof(Vused) * size +
			sizeof(u16));
	q = malloc(sizeof(*q) + sizeof(void*) * size);
	p = mallocalign(bytes, PGSZ, 0, 0);
	if(p == nil || q == nil){
		print("virtio9p: no memory for Vqueue\n");
		free(p);
		free(q);
		return nil;
	}
	memset(q, 0, sizeof(*q) + sizeof(void*) * size);
	memset(p, 0, bytes);

	q->desc = (void*)p;
	p += sizeof(Vdesc) * size;
	q->avail = (void*)p;
	p += VringSize;
	q->availent = (void*)p;
	p += sizeof(u16) * size;
	q->availevent = (void*)p;
	p += sizeof(u16);

	p = (u8*)PGROUND((usize)p);
	q->used = (void*)p;
	p += VringSize;
	q->usedent = (void*)p;
	p += sizeof(Vused) * size;
	q->usedevent = (void*)p;

	q->free = -1;
	q->nfree = q->size = size;
	for(i = 0; i < size; i++){
		q->desc[i].next = q->free;
		q->free = i;
	}

	return q;
}

#ifdef __aarch64__
/* VirtIO 1.x MMIO registers on QEMU virt. The FDT supplies every aperture. */
enum {
	Vmagic = 0x000,
	Vversion = 0x004,
	Vdevice = 0x008,
	Vdevfeatures = 0x010,
	Vdevselect = 0x014,
	Vdrvfeatures = 0x020,
	Vdrvselect = 0x024,
	Vguestpagesize = 0x028,
	Vqueuesel = 0x030,
	Vqueuemax = 0x034,
	Vqueuenum = 0x038,
	Vqueuealign = 0x03c,
	Vqueuepfn = 0x040,
	Vqueueready = 0x044,
	Vnotify = 0x050,
	Vinterrupt = 0x060,
	Vinterruptack = 0x064,
	Vstatus = 0x070,
	Vdescaddr = 0x080,
	Vavailaddr = 0x090,
	Vusedaddr = 0x0a0,
	Vconfigbase = 0x100,
};

static Fdtvirtio virtioaperture[Maxfdtvirtio];
static int nvirtioaperture;

/* Other virtio-mmio drivers (net) share the apertures the FDT gave us. */
int
arm64virtioapatures(Fdtvirtio *out, int max)
{
	int n = nvirtioaperture < max ? nvirtioaperture : max;

	if(n > 0)
		memmove(out, virtioaperture, (usize)n * sizeof *out);
	return n;
}

void
arm64virtio9pconfigure(Fdtinfo *info)
{
	int i;

	nvirtioaperture = info->nvirtio;
	for(i = 0; i < nvirtioaperture; i++)
		virtioaperture[i] = info->virtio[i];
}

static u32
mmread(Ctlr *c, int off)
{
	return *(volatile u32 *)(c->mmio + off);
}

static void
mmwrite(Ctlr *c, int off, u32 value)
{
	*(volatile u32 *)(c->mmio + off) = value;
}

static void
mmaddr(Ctlr *c, int off, u64 addr)
{
	mmwrite(c, off, (u32)addr);
	mmwrite(c, off+4, (u32)(addr>>32));
}

static void
readtag(Ctlr *c)
{
	u16 n;
	int i;

	c->tag[0] = 0;
	if((c->feat[0] & Fmounttag) == 0)
		return;
	n = c->mmio[Vconfigbase] | c->mmio[Vconfigbase+1]<<8;
	if(n >= sizeof(c->tag))
		n = sizeof(c->tag)-1;
	for(i = 0; i < n; i++)
		c->tag[i] = c->mmio[Vconfigbase+2+i];
	c->tag[n] = 0;
}

static void
v9probe(void)
{
	Ctlr *c, **tail;
	Vqueue *q;
	Slot *s;
	int i, j, n, ndev;
	u64 base;

	if(probed)
		return;
	probed = 1;
	ndev = 0;
	tail = &ctlrs;
	for(i = 0; i < nvirtioaperture; i++){
		base = virtioaperture[i].base;
		if(base == 0 || virtioaperture[i].size < 0x200)
			continue;
		c = malloc(sizeof(*c));
		if(c == nil)
			break;
		memset(c, 0, sizeof(*c));
		c->mmio = (volatile u8 *)(usize)base;
		c->version = mmread(c, Vversion);
		if(mmread(c, Vmagic) != 0x74726976 ||
		   (c->version != 1 && c->version != 2) ||
		   mmread(c, Vdevice) != Typ9p){
			free(c);
			continue;
		}
		mmwrite(c, Vstatus, 0);
		mmwrite(c, Vstatus, Acknowledge | Driver);
		if(c->version == 2){
			mmwrite(c, Vdevselect, 1);
			c->feat[1] = mmread(c, Vdevfeatures);
		}
		mmwrite(c, Vdevselect, 0);
		c->feat[0] = mmread(c, Vdevfeatures);
		if(c->version == 2 && (c->feat[1] & 1) == 0){
			mmwrite(c, Vstatus, Failed);
			free(c);
			continue;
		}
		if(c->version == 2){
			mmwrite(c, Vdrvselect, 1);
			mmwrite(c, Vdrvfeatures, 1);
			mmwrite(c, Vdrvselect, 0);
		}
		mmwrite(c, Vdrvfeatures, c->feat[0] & Fmounttag);
		if(c->version == 2)
			mmwrite(c, Vstatus, Acknowledge | Driver | FeaturesOk);
		if(c->version == 2 && (mmread(c, Vstatus) & FeaturesOk) == 0){
			mmwrite(c, Vstatus, Failed);
			free(c);
			continue;
		}
		mmwrite(c, Vqueuesel, 0);
		if((c->version == 2 && mmread(c, Vqueueready) != 0) ||
		   (c->version == 1 && mmread(c, Vqueuepfn) != 0)){
			mmwrite(c, Vstatus, Failed);
			free(c);
			continue;
		}
		n = v9pqueuesize(mmread(c, Vqueuemax), 64);
		if(n < 2){
			mmwrite(c, Vstatus, Failed);
			free(c);
			continue;
		}
		q = mkvqueue(n);
		if(q == nil){
			mmwrite(c, Vstatus, Failed);
			free(c);
			continue;
		}
		q->idx = 0;
		q->notify = (void *)(c->mmio + Vnotify);
		c->vq = q;
		mmwrite(c, Vqueuenum, n);
		coherence();
		if(c->version == 2){
			mmaddr(c, Vdescaddr, PADDR(q->desc));
			mmaddr(c, Vavailaddr, PADDR(q->avail));
			mmaddr(c, Vusedaddr, PADDR(q->used));
			mmwrite(c, Vqueueready, 1);
		}else{
			mmwrite(c, Vguestpagesize, PGSZ);
			mmwrite(c, Vqueuealign, PGSZ);
			mmwrite(c, Vqueuepfn, PADDR(q->desc)/PGSZ);
		}
		readtag(c);
		c->nslot = n/2;
		if(c->nslot > Maxslot)
			c->nslot = Maxslot;
		c->slot = malloc(sizeof(Slot) * c->nslot);
		if(c->slot == nil)
			panic("virtio9p: no memory for slots");
		memset(c->slot, 0, sizeof(Slot) * c->nslot);
		for(j = 0; j < c->nslot; j++){
			s = &c->slot[j];
			s->out = malloc(Msize+64);
			s->in = malloc(Msize);
			if(s->out == nil || s->in == nil)
				panic("virtio9p: no memory for slot buffers");
			s->next = c->sfree;
			c->sfree = s;
		}
		*tail = c;
		tail = &c->next;
		print("#9/%d: virtio-mmio v%d 9p tag \"%s\" nslot %d msize %d\n",
			ndev++, c->version, c->tag, c->nslot, Msize);
	}
}

static void
v9start(Ctlr *c)
{
	if(c->started)
		return;
	coherence();
	mmwrite(c, Vstatus, Acknowledge | Driver |
		(c->version == 2 ? FeaturesOk : 0) | DriverOk);
	c->started = 1;
}

#else
static Pcicap*
findvirtiocap(Pcidev *p, int typ)
{
	for(Pcicap *c = p->caplist; c != nil; c = c->link){
		if(c->vndr == PciCapVND && c->type == typ)
			return c;
	}
	return nil;
}


static void
readtag(Ctlr *c)
{
	Pcicap *cap;
	Vio dc;
	int n, i;

	c->tag[0] = 0;
	if((c->feat[0] & Fmounttag) == 0)
		return;
	cap = findvirtiocap(c->pci, 4);
	if(cap == nil)
		return;
	if(virtiomapregs(c->pci, cap, 2, &dc) == nil)
		return;
	n = vin16(&dc, 0);
	if(n >= sizeof(c->tag))
		n = sizeof(c->tag) - 1;
	for(i = 0; i < n; i++)
		c->tag[i] = vin8(&dc, 2+i);
	c->tag[n] = 0;
	virtiounmap(&dc, 2 + n);
}

static void
v9probe(void)
{
	Ctlr *c, **tail;
	Pcidev *p;
	Vqueue *q;
	Slot *s;
	Pcicap *cap1, *cap2, *cap3;
	int n, i, ndev, rno;

	if(probed)
		return;
	probed = 1;

	ndev = 0;
	tail = &ctlrs;
	for(p = nil; (p = pcimatch(p, 0x1AF4, 0x1040 + Typ9p)) != nil;){
		if(p->rid == 0)
			continue;

		rno = PciBAR0 - 4;
		for(i = 0; i < nelem(p->mem); i++){
			rno += 4;
			p->mem[i].bar = pcicfgr32(p, rno);
			p->mem[i].size = pcibarsize(p, rno);
		}

		cap1 = findvirtiocap(p, 1);
		if(cap1 == nil){
			print("v9probe: no cap1\n");
			continue;
		}
		Vio cfg;
		if(virtiomapregs(p, cap1, Vconf_sz, &cfg) == nil){
			print("v9probe: no cfg map bar %d len %d bar0 %ux\n", cap1->bar, cap1->length, p->mem[cap1->bar].bar);
			continue;
		}

		cap3 = findvirtiocap(p, 3);
		if(cap3 == nil)
			continue;

		cap2 = findvirtiocap(p, 2);
		if(cap2 == nil)
			continue;

		c = malloc(sizeof(*c));
		if(c == nil){
			print("virtio9p: no memory for Ctlr\n");
			break;
		}
		c->pci = p;
		c->cfg = cfg;
		if(virtiomapregs(p, cap3, 1, &c->isr) == nil){
baddev:
			free(c);
			continue;
		}

		if(virtiomapregs(p, cap2, 2, &c->notify) == nil)
			goto baddev;
		c->notifyoffmult = pcicfgr32(p, cap2->cfg + 16);

		/* Reset then acknowledge */
		vout8(&c->cfg, Vconf_status, 0);
		while(vin8(&c->cfg, Vconf_status) != 0)
			delay(1);
		vout8(&c->cfg, Vconf_status, Acknowledge | Driver);

		/* Negotiate features: VERSION_1 (bit 32) and mount tag */
		vout32(&c->cfg, Vconf_devfeatsel, 1);
		c->feat[1] = vin32(&c->cfg, Vconf_devfeat);
		vout32(&c->cfg, Vconf_devfeatsel, 0);
		c->feat[0] = vin32(&c->cfg, Vconf_devfeat);
		vout32(&c->cfg, Vconf_drvfeatsel, 1);
		vout32(&c->cfg, Vconf_drvfeat, c->feat[1] & 1);
		vout32(&c->cfg, Vconf_drvfeatsel, 0);
		vout32(&c->cfg, Vconf_drvfeat, c->feat[0] & Fmounttag);
		vout8(&c->cfg, Vconf_status, vin8(&c->cfg, Vconf_status) | FeaturesOk);
		if((vin8(&c->cfg, Vconf_status) & FeaturesOk) == 0){
			print("virtio9p: device rejected features\n");
			goto baddev;
		}

		/* Request queue 0 */
		vout16(&c->cfg, Vconf_queuesel, 0);
		n = v9pqueuesize(vin16(&c->cfg, Vconf_queuesize), Maxslot * 2);
		if(n == 0){
			print("virtio9p: bad queue size %d\n", n);
			goto baddev;
		}
		q = mkvqueue(n);
		if(q == nil)
			goto baddev;
		q->idx = 0;
		c->vq = q;
		coherence();
		vout64(&c->cfg, Vconf_queuedesc, PADDR(q->desc));
		vout64(&c->cfg, Vconf_queueavail, PADDR(q->avail));
		vout64(&c->cfg, Vconf_queueused, PADDR(q->used));

		readtag(c);

		c->nslot = n / 2;
		if(c->nslot > Maxslot)
			c->nslot = Maxslot;
		c->slot = malloc(sizeof(Slot) * c->nslot);
		if(c->slot == nil)
			goto baddev;
		c->sfree = nil;
		for(i = 0; i < c->nslot; i++){
			s = &c->slot[i];
			s->out = malloc(Msize + 64);
			s->in = malloc(Msize);
			if(s->out == nil || s->in == nil){
				print("virtio9p: no memory for slots\n");
				goto baddev;
			}
			s->next = c->sfree;
			c->sfree = s;
		}

		*tail = c;
		tail = &c->next;
		print("#9/%d: virtio9p tag \"%s\" nslot %d msize %d\n",
			ndev++, c->tag, c->nslot, Msize);
	}
	if(ctlrs == nil)
		probed = 0;
}

static void
v9start(Ctlr *c)
{
	if(c->started)
		return;
	pcisetbme(c->pci);
	intrenable(c->pci->intl, v9interrupt, c, c->pci->tbdf, "virtio9p");
	coherence();
	vout16(&c->cfg, Vconf_queuesel, 0);
	vout16(&c->cfg, Vconf_queueenable, 1);
	vout8(&c->cfg, Vconf_status, vin8(&c->cfg, Vconf_status) | DriverOk);
	c->started = 1;
}
#endif

static void
vqharvest(Ctlr *c)
{
	Vqueue *q;
	Slot *s;
	u32 id;
	int free, m, ix, next;

	q = c->vq;
	m = q->size - 1;
#ifdef __aarch64__
	if(mmread(c, Vinterrupt) != 0)
		mmwrite(c, Vinterruptack, mmread(c, Vinterrupt));
#endif
	ilock(&q->l);
	while((q->lastused ^ q->used->idx) & 0xFFFF){
		ix = q->lastused & m;
		id = q->usedent[ix].id;
		if(!v9pindexvalid(id, q->size) || q->rock[id] == nil){
			print("virtio9p: invalid used descriptor %ud\n", id);
			c->failed = 1;
			q->lastused++;
			break;
		}
		next = q->desc[id].next;
		if(!v9pindexvalid(next, q->size) ||
		   !v9pchain2valid(id, q->desc[id].flags, next,
			q->desc[next].flags, q->size)){
			print("virtio9p: invalid descriptor chain %ud\n", id);
			c->failed = 1;
			q->lastused++;
			break;
		}
		s = q->rock[id];
		q->rock[id] = nil;
		if(s != nil)
			s->inlen = q->usedent[ix].len;
		q->lastused++;
		do {
			free = id;
			id = q->desc[free].next;
			q->desc[free].next = q->free;
			q->free = free;
			q->nfree++;
		} while(q->desc[free].flags & Next);
		if(s != nil){
			s->next = nil;
			if(c->donetl != nil)
				c->donetl->next = s;
			else
				c->donehd = s;
			c->donetl = s;
		}
	}
	iunlock(&q->l);
	wakeup(&c->rwait);
	wakeup(&c->wwait);
}

#ifndef __aarch64__
static void
v9interrupt(Ureg *ur, void *arg)
{
	Ctlr *c = arg;
	USED(ur);
	if(vin8(&c->isr, 0) & 1)
		vqharvest(c);
}
#endif

static int
havereply(void *arg)
{
	Ctlr *c;

	c = arg;
	return c->donehd != nil || c->failed;
}

static int
haveslot(void *arg)
{
	Ctlr *c;

	c = arg;
	return c->sfree != nil || c->failed;
}

static Slot*
getslot(Ctlr *c)
{
	Proc *up = externup();
	Vqueue *q;
	Slot *s;

	q = c->vq;
	ilock(&q->l);
	while(c->sfree == nil && !c->failed){
		iunlock(&q->l);
		while(waserror())
			;
		tsleep(&c->wwait, haveslot, c, 1000);
		poperror();
		vqharvest(c);
		ilock(&q->l);
	}
	if(c->failed){
		iunlock(&q->l);
		error("virtio9p: device queue failed");
	}
	s = c->sfree;
	c->sfree = s->next;
	s->next = nil;
	s->decoded = 0;
	iunlock(&q->l);
	return s;
}

static void
putslot(Ctlr *c, Slot *s)
{
	Vqueue *q;

	q = c->vq;
	ilock(&q->l);
	s->next = c->sfree;
	c->sfree = s;
	iunlock(&q->l);
	wakeup(&c->wwait);
}

static Slot*
getreply(Ctlr *c)
{
	Proc *up = externup();
	Vqueue *q;
	Slot *s;

	q = c->vq;
	ilock(&q->l);
	while(c->donehd == nil && !c->failed){
		iunlock(&q->l);
		while(waserror())
			;
		tsleep(&c->rwait, havereply, c,
#ifdef __aarch64__
		       1);
#else
		       10);
#endif
		poperror();
		if(c->donehd == nil)
			vqharvest(c);
		ilock(&q->l);
	}
	if(c->failed){
		iunlock(&q->l);
		error("virtio9p: device queue failed");
	}
	s = c->donehd;
	c->donehd = s->next;
	if(c->donehd == nil)
		c->donetl = nil;
	iunlock(&q->l);
	s->next = nil;
	return s;
}

static void
submit(Ctlr *c, Slot *s, long outlen)
{
	Vqueue *q;
	Vdesc *d;
	int head, free;

	q = c->vq;
	ilock(&q->l);
	head = free = q->free;
	d = &q->desc[free]; free = d->next;
	d->addr = PADDR(s->out);
	d->len = outlen;
	d->flags = Next;
	d = &q->desc[free]; free = d->next;
	d->addr = PADDR(s->in);
	d->len = Msize;
	d->flags = Write;
	q->free = free;
	q->nfree -= 2;
	q->rock[head] = s;
	q->availent[q->avail->idx & (q->size - 1)] = head;
	coherence();
	q->avail->idx++;
	iunlock(&q->l);
	if((q->used->flags & 1) == 0){
#ifdef __aarch64__
		mmwrite(c, Vnotify, q->idx);
#else
		{
			int off = c->notifyoffmult * vin16(&c->cfg, Vconf_queuenotifyoff);
			if(c->notify.type == Vio_port)
				outs(c->notify.port + off, q->idx);
			else
				*(u16*)(c->notify.mem + off) = q->idx;
		}
#endif
	}
}

static void
v9flush(Ctlr *c)
{
	Vqueue *q;
	Slot *s, *nx;

	q = c->vq;
	ilock(&q->l);
	if(c->cur != nil){
		c->cur->next = c->sfree;
		c->sfree = c->cur;
		c->cur = nil;
	}
	for(s = c->donehd; s != nil; s = nx){
		nx = s->next;
		s->next = c->sfree;
		c->sfree = s;
	}
	c->donehd = c->donetl = nil;
	iunlock(&q->l);
}

static Ctlr*
ctlrindex(int i)
{
	Ctlr *c;
	for(c = ctlrs; c != nil && i > 0; c = c->next, i--)
		;
	return c;
}

static int
v9gen(Chan *c, char *unused, Dirtab *dt, int ndt, int s, Dir *dp)
{
	Qid q;
	char *buf;
	USED(unused);
	USED(dt);
	USED(ndt);

	if(ctlrs == nil)
		v9probe();
	if(s == DEVDOTDOT){
		mkqid(&q, 0, 0, QTDIR);
		devdir(c, q, "#9", 0, eve, DMDIR | 0555, dp);
		return 1;
	}
	if(ctlrindex(s) == nil)
		return -1;
	/*
	 * devdir stores the pointer, and devdirread converts the Dir after
	 * this function has returned, so the name cannot live in a local
	 * frame: every driver uses up->genbuf for it.
	 */
	buf = externup()->genbuf;
	snprint(buf, sizeof externup()->genbuf, "%d", s);
	mkqid(&q, s + 1, 0, QTFILE);
	devdir(c, q, buf, 0, eve, 0660, dp);
	return 1;
}

static void
v9reset(void)
{
	v9probe();
}

static Chan*
v9attach(char *spec)
{
	return devattach('9', spec);
}

static Walkqid*
v9walk(Chan *c, Chan *nc, char **name, int nname)
{
	return devwalk(c, nc, name, nname, nil, 0, v9gen);
}

static int
v9stat(Chan *c, u8 *dp, int n)
{
	return devstat(c, dp, n, nil, 0, v9gen);
}

static Chan*
v9open(Chan *c, int omode)
{
	Ctlr *cl;

	if(c->qid.type & QTDIR){
		if(ctlrs == nil)
			v9probe();
		return devopen(c, omode, nil, 0, v9gen);
	}
	cl = ctlrindex(c->qid.path - 1);
	if(cl == nil)
		error(Enonexist);
	if(incref(&cl->inuse) > 1){
		decref(&cl->inuse);
		error(Einuse);
	}
	c->aux = cl;
	cl->unix = 0;
	c->mode = openmode(omode);
	c->flag |= COPEN;
	c->offset = 0;
	c->iounit = Msize - IOHDRSZ;
	v9start(cl);
	return c;
}

static void
v9close(Chan *c)
{
	Ctlr *cl;

	if((c->flag & COPEN) == 0 || (c->qid.type & QTDIR))
		return;
	cl = c->aux;
	if(cl != nil){
		Fid *f;
		int i;

		v9flush(cl);
		lock(&cl->fidlk);
		for(i = 0; i < nelem(cl->fidtab); i++){
			while((f = cl->fidtab[i]) != nil){
				cl->fidtab[i] = f->next;
				free(f);
			}
		}
		unlock(&cl->fidlk);
		decref(&cl->inuse);
	}
}

/*
 * A directory read comes back as a sequence of stat records, and under
 * .u each record carries the extension and the numeric ids.  The device
 * has to know which fids are directories to know when to cut those off,
 * so it remembers what the walks and opens said.
 */
static Fid*
v9fid(Ctlr *c, u32 fid, int create)
{
	Fid *f, **l;
	int h;

	h = (int)((fid * 2654435761u) % nelem(c->fidtab));
	lock(&c->fidlk);
	for(l = &c->fidtab[h]; (f = *l) != nil; l = &f->next)
		if(f->fid == fid)
			break;
	if(f == nil && create){
		f = malloc(sizeof *f);
		if(f != nil){
			f->fid = fid;
			f->isdir = 0;
			f->next = c->fidtab[h];
			c->fidtab[h] = f;
		}
	}
	unlock(&c->fidlk);
	return f;
}

static void
v9fidset(Ctlr *c, u32 fid, int isdir)
{
	Fid *f;

	f = v9fid(c, fid, 1);
	if(f != nil)
		f->isdir = isdir;
}

static int
v9fidisdir(Ctlr *c, u32 fid)
{
	Fid *f;

	f = v9fid(c, fid, 0);
	return f != nil && f->isdir;
}

static void
v9fiddel(Ctlr *c, u32 fid)
{
	Fid *f, **l;
	int h;

	h = (int)((fid * 2654435761u) % nelem(c->fidtab));
	lock(&c->fidlk);
	for(l = &c->fidtab[h]; (f = *l) != nil; l = &f->next)
		if(f->fid == fid){
			*l = f->next;
			free(f);
			break;
		}
	unlock(&c->fidlk);
}

/* where the 9P2000 stat record of length rl ends and .u's tail begins */
static int
v9uend(u8 *p, int rl)
{
	int o, i;

	o = BIT16SZ + 2 + 4 + QIDSZ + 4 + 4 + 4 + 8;
	for(i = 0; i < 4; i++){
		if(o + BIT16SZ > rl)
			return -1;
		o += BIT16SZ + GBIT16(p+o);
		if(o > rl)
			return -1;
	}
	return o;
}

/* cut the .u tail off one stat record, writing it at q (q <= p) */
static int
v9ustat(u8 *q, u8 *p, int rl)
{
	int e;

	e = v9uend(p, rl);
	if(e < 0)
		return 0;
	memmove(q, p, e);
	PBIT16(q, e - BIT16SZ);
	return e;
}

/*
 * The server behind virtio speaks 9P2000.u or 9P2000.L; devmnt speaks
 * 9P2000.  The device is the only place that knows what is on the other
 * end of the virtqueue, so the dialect is converted here: T-messages are
 * re-encoded into .u on the way out and R-messages are turned back into
 * 9P2000 on the way in.
 *
 * The .u delta from 9P2000 is small:
 *
 *	Tversion	ask for "9P2000.u"; drop the suffix from the reply
 *			so devmnt still sees the version it asked for
 *	Tauth/Tattach	n_uname[4] appended (~0: prefer the name)
 *	Tcreate		extension[s] appended (empty for a plain file)
 *	Twstat		the stat grows extension[s] + n_uid/n_gid/n_muid
 *	Rstat		the same fields are cut off again
 *	Rerror		errno[4] appended by the server, cut off
 *
 * Twalk, Topen, Tread, Twrite, Tclunk, Tremove and Tflush are identical
 * in both dialects.  A server that answers plain "9P2000" is spoken to
 * in plain 9P2000 from then on.
 */
static int
v9enc(Ctlr *c, u8 *m, int n)
{
	int op, o, l;

	if(n < BIT32SZ + BIT8SZ + BIT16SZ || GBIT32(m) != n)
		return n;
	op = m[BIT32SZ];
	if(op == Tversion){
		o = BIT32SZ + BIT8SZ + BIT16SZ + BIT32SZ;
		if(o + BIT16SZ > n)
			return n;
		l = GBIT16(m+o);
		if(l == 6 && memcmp(m+o+BIT16SZ, "9P2000", 6) == 0){
			if(n + 2 > Msize + 64)
				return -1;
			m[o+BIT16SZ+l] = '.';
			m[o+BIT16SZ+l+1] = 'u';
			PBIT16(m+o, l+2);
			n += 2;
			PBIT32(m, n);
		}
		return n;
	}
	if(c->unix == 0)
		return n;
	switch(op){
	case Tauth:
	case Tattach:
		if(n + BIT32SZ > Msize + 64)
			return -1;
		/* n_uname = ~0: let the server use the name */
		memset(m+n, 0xff, BIT32SZ);
		n += BIT32SZ;
		break;
	case Tcreate:
		if(n + BIT16SZ > Msize + 64)
			return -1;
		PBIT16(m+n, 0);
		n += BIT16SZ;
		break;
	case Twstat:
		if(n + BIT16SZ + 3*BIT32SZ > Msize + 64)
			return -1;
		o = BIT32SZ + BIT8SZ + BIT16SZ + BIT32SZ;
		if(o + BIT16SZ > n)
			return n;
		memset(m+n, 0, BIT16SZ + 3*BIT32SZ);
		PBIT16(m+o, GBIT16(m+o) + BIT16SZ + 3*BIT32SZ);
		n += BIT16SZ + 3*BIT32SZ;
		break;
	}
	PBIT32(m, n);
	return n;
}

static void
v9dec(Ctlr *c, Slot *s)
{
	u8 *m;
	int n, op, o, p, l, i;

	if(s->decoded)
		return;
	s->decoded = 1;
	m = s->in;
	n = s->inlen;
	if(n < BIT32SZ + BIT8SZ + BIT16SZ)
		return;
	op = m[BIT32SZ];
	switch(op){
	case Rversion:
		o = BIT32SZ + BIT8SZ + BIT16SZ + BIT32SZ;
		if(o + BIT16SZ > n)
			break;
		l = GBIT16(m+o);
		if(l < 2 || o + BIT16SZ + l > n)
			break;
		if(memcmp(m+o+BIT16SZ+l-2, ".u", 2) != 0)
			break;
		c->unix = 1;
		/* version[s] is the last field of the reply */
		PBIT16(m+o, l-2);
		n -= 2;
		PBIT32(m, n);
		s->inlen = n;
		break;
	case Rerror:
		if(c->unix == 0 || n < BIT32SZ + BIT8SZ + BIT16SZ + BIT32SZ)
			break;
		n -= BIT32SZ;
		PBIT32(m, n);
		s->inlen = n;
		break;
	case Rstat: {
		int base, len;

		if(c->unix == 0)
			break;
		base = BIT32SZ + BIT8SZ + BIT16SZ;
		o = base;
		/*
		 * QEMU marshals Rstat as "wS": a zero 2-byte count and then
		 * the stat record, which carries its own size field.  Skip
		 * the count when it is there; a server that writes only the
		 * record is recognised by the record length matching.
		 */
		if(n - o >= 2*BIT16SZ && GBIT16(m+o) == 0 &&
		   GBIT16(m+o+BIT16SZ) + BIT16SZ == (u32)(n - (o+BIT16SZ)))
			o += BIT16SZ;
		len = v9uend(m+o, n-o);
		if(len < 0)
			break;
		PBIT16(m+o, len - BIT16SZ);
		memmove(m+base, m+o, len);
		n = base + len;
		PBIT32(m, n);
		s->inlen = n;
		break;
	}
	case Rattach:
	case Ropen:
	case Rcreate:
		/* qid[13] follows the header */
		if(s->hasfid && n >= BIT32SZ + BIT8SZ + BIT16SZ + QIDSZ)
			v9fidset(c, s->fid, (m[7] & QTDIR) != 0);
		break;
	case Rwalk:
		if(s->hasfid && n >= BIT32SZ + BIT8SZ + BIT16SZ + BIT16SZ){
			int nq;

			nq = GBIT16(m+7);
			if(nq > 0 && n >= 9 + nq*QIDSZ)
				v9fidset(c, s->newfid,
					(m[9 + (nq-1)*QIDSZ] & QTDIR) != 0);
			else if(nq == 0)
				v9fidset(c, s->newfid, v9fidisdir(c, s->fid));
		}
		break;
	case Rclunk:
	case Rremove:
		if(s->hasfid)
			v9fiddel(c, s->fid);
		break;
	case Rread:
		if(c->unix && s->op == Tread &&
		   v9fidisdir(c, s->fid) && n >= 11){
			int cnt, rl, e;
			u8 *p, *end, *q;

			cnt = GBIT32(m+7);
			if(cnt > n - 11)
				cnt = n - 11;
			p = m + 11;
			end = p + cnt;
			q = p;
			while(p + BIT16SZ <= end){
				rl = BIT16SZ + GBIT16(p);
				if(p + rl > end)
					break;
				e = v9ustat(q, p, rl);
				if(e == 0)
					break;
				q += e;
				p += rl;
			}
			if(p == end){
				cnt = q - (m + 11);
				PBIT32(m+7, cnt);
				n = 11 + cnt;
				PBIT32(m, n);
				s->inlen = n;
			}
		}
		break;
	}
}

static i32
v9read(Chan *c, void *a, i32 n, i64 off)
{
	Ctlr *cl;
	Slot *s;
	i32 k;
	USED(off);

	if(c->qid.type & QTDIR)
		return devdirread(c, a, n, nil, 0, v9gen);
	cl = c->aux;
	s = cl->cur;
	if(s == nil){
		s = getreply(cl);
		s->rp = 0;
		v9dec(cl, s);
		cl->cur = s;
	}
	k = s->inlen - s->rp;
	if(k > n)
		k = n;
	memmove(a, s->in + s->rp, k);
	s->rp += k;
	if(s->rp >= s->inlen){
		cl->cur = nil;
		putslot(cl, s);
	}
	return k;
}

static i32
v9write(Chan *c, void *a, i32 n, i64 off)
{
	Ctlr *cl;
	Slot *s;
	u8 *m;
	i32 k;
	USED(off);

	if(c->qid.type & QTDIR)
		error(Eperm);
	if(!v9pmessagevalid(a, n, Msize + 64))
		error("invalid 9P message framing");

	cl = c->aux;
	m = a;
	s = getslot(cl);
	k = n;

	s->op = m[BIT32SZ];
	s->fid = 0;
	s->newfid = 0;
	s->hasfid = 0;
	if(n >= BIT32SZ + BIT8SZ + BIT16SZ + BIT32SZ){
		switch(s->op){
		case Tattach:
		case Topen:
		case Tcreate:
		case Tread:
		case Twrite:
		case Tclunk:
		case Tremove:
		case Tstat:
		case Twstat:
			s->fid = GBIT32(m + BIT32SZ + BIT8SZ + BIT16SZ);
			s->hasfid = 1;
			break;
		case Twalk:
			if(n >= BIT32SZ + BIT8SZ + BIT16SZ + 2*BIT32SZ){
				s->fid = GBIT32(m + BIT32SZ + BIT8SZ + BIT16SZ);
				s->newfid = GBIT32(m + BIT32SZ + BIT8SZ + BIT16SZ + BIT32SZ);
				s->hasfid = 1;
			}
			break;
		}
	}

	memmove(s->out, m, n);
	n = v9enc(cl, s->out, n);
	if(n < 0){
		putslot(cl, s);
		error("virtio9p: message too large");
	}
	submit(cl, s, n);
	return k;
}

Dev virtio9pdevtab = {
	.dc = '9',
	.name = "virtio9p",

	.reset = v9reset,
	.init = devinit,
	.shutdown = devshutdown,
	.attach = v9attach,
	.walk = v9walk,
	.stat = v9stat,
	.open = v9open,
	.create = devcreate,
	.close = v9close,
	.read = v9read,
	.bread = devbread,
	.write = v9write,
	.bwrite = devbwrite,
	.remove = devremove,
	.wstat = devwstat,
};
