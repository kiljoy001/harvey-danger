/* Bring Harvey's shared process scheduler online after the ARM64 probes. */
#include <u.h>
#include "../port/lib.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"
#include "fdt.h"
#include "vop2.h"
#include "rkiommu.h"
#include "phys.h"
#include "mmu.h"
#include "user.h"
#include "userprobe.h"
#include "userland.h"
#include <tos.h>

extern void arm64uartputs(char *);
extern void (*consuartputs)(char *, int);
static Queue *consolekbdq;
static u64 consoleuartbase;
static u32 consoleuarttype;

static int
consoleuartgetc(void)
{
	volatile u32 *uart;

	if(consoleuartbase == 0)
		return -1;
	uart = (volatile u32 *)consoleuartbase;
	if(consoleuarttype == Fdtdwuart){
		if((uart[0x14/4] & 1) == 0)
			return -1;
		return uart[0] & 0xff;
	}
	if(consoleuarttype == Fdtpl011){
		if(uart[0x18/4] & (1<<4))
			return -1;
		return uart[0] & 0xff;
	}
	return -1;
}

static void
consoleuartpoll(void)
{
	char buf[64];
	int c, n;

	if(consolekbdq == nil)
		return;
	n = 0;
	while(n < sizeof buf && (c = consoleuartgetc()) >= 0)
		buf[n++] = c;
	if(n != 0)
		consinput(buf, n);
}

static void
consoleuartinit(Fdtinfo *info)
{
	consoleuartbase = info->uartbase;
	consoleuarttype = info->uarttype;
	consolekbdq = qopen(4 * 1024, 0, nil, nil);
	if(consolekbdq == nil){
		arm64uartputs("HARVEY-ARM64 CONSOLE-QUEUE FAIL\n");
		return;
	}
	addkbdq(consolekbdq, -1);
	addclock0link(consoleuartpoll, 10);
}
extern void arm64clockready(void);
extern void arm64smpinit(Fdtinfo *);
extern void arm64virtio9pconfigure(Fdtinfo *);
extern void arm64pnpinit(Fdtinfo *);
extern u64 arm64dmabase, arm64dmasize;
extern u64 arm64teeshmbase, arm64teeshmsize;
extern Dev etherdevtab, ipdevtab;
extern Dev rootdevtab;
extern Dev virtio9pdevtab;
extern Dev ringdevtab;
extern Dev pnpdevtab;

static Chan *
ringfile(Chan *root, char *name, int mode)
{
	Walkqid *walk;
	Chan *file;

	walk = ringdevtab.walk(root, nil, &name, 1);
	if(walk == nil || walk->nqid != 1 || walk->clone == nil)
		panic("ARM64 9ring walk failed");
	file = walk->clone;
	free(walk);
	ringdevtab.open(file, mode);
	return file;
}

static void
ringprobe(void)
{
	static u8 request[] = {
		19, 0, 0, 0, 100, 42, 0,
		0x18, 0, 1, 0, 6, 0, '9', 'P', '2', '0', '0', '0',
	};
	static u8 response[] = {
		19, 0, 0, 0, 101, 42, 0,
		0x18, 0, 1, 0, 6, 0, '9', 'P', '2', '0', '0', '0',
	};
	u8 received[32];
	Chan *server, *client, *announce, *connect, *listen;
	int n;

	server = ringdevtab.attach("!arm64probe");
	announce = ringfile(server, "announce", OREAD);
	client = ringdevtab.attach("arm64probe");
	connect = ringfile(client, "connect", ORDWR);
	listen = ringfile(server, "listen", ORDWR);
	n = ringdevtab.write(connect, request, sizeof(request), 0);
	if(n != sizeof(request))
		panic("ARM64 9ring request write failed");
	n = ringdevtab.read(listen, received, sizeof(received), 0);
	if(n != sizeof(request) || memcmp(received, request, n) != 0)
		panic("ARM64 9ring request invalid");
	n = ringdevtab.write(listen, response, sizeof(response), 0);
	if(n != sizeof(response))
		panic("ARM64 9ring response write failed");
	n = ringdevtab.read(connect, received, sizeof(received), 0);
	if(n != sizeof(response) || memcmp(received, response, n) != 0)
		panic("ARM64 9ring response invalid");
	cclose(listen);
	cclose(connect);
	cclose(client);
	cclose(announce);
	cclose(server);
	arm64uartputs("HARVEY-ARM64 9RING PASS\n");
}

static void
virtio9pprobe(void)
{
	static u8 badrequest[] = {8, 0, 0, 0, 100, 1, 0};
	static u8 request[] = {
		19, 0, 0, 0, 100, 255, 255,
		0x18, 0, 1, 0, 6, 0, '9', 'P', '2', '0', '0', '0',
	};
	u8 reply[64];
	Chan *root, *stream;
	Walkqid *walk;
	char *name;
	int n;
	Proc *up;

	root = virtio9pdevtab.attach("");
	name = "0";
	walk = virtio9pdevtab.walk(root, nil, &name, 1);
	if(walk == nil || walk->nqid != 1 || walk->clone == nil){
		if(walk != nil)
			free(walk);
		cclose(root);
		return;
	}
	stream = walk->clone;
	free(walk);
	cclose(root);
	virtio9pdevtab.open(stream, ORDWR);
	up = externup();
	if(waserror()){
		arm64uartputs("HARVEY-ARM64 VIRTIO-9P FRAMING PASS\n");
	}else{
		virtio9pdevtab.write(stream, badrequest, sizeof(badrequest), 0);
		poperror();
		panic("ARM64 virtio9p accepted invalid frame");
	}
	n = virtio9pdevtab.write(stream, request, sizeof(request), 0);
	if(n != sizeof(request))
		panic("ARM64 virtio9p Tversion write failed");
	n = virtio9pdevtab.read(stream, reply, sizeof(reply), 0);
	if(n < 13 || reply[4] != 101 || reply[5] != 255 || reply[6] != 255 ||
	   reply[0] != n)
		panic("ARM64 virtio9p Rversion invalid");
	cclose(stream);
	arm64uartputs("HARVEY-ARM64 VIRTIO-9P PASS\n");
}

static void
uartwrite(char *buf, int n)
{
	char c[2];

	c[1] = 0;
	while(n-- > 0){
		c[0] = *buf++;
		arm64uartputs(c);
	}
}

static volatile int workerphase;
static volatile int userprocessphase;
static Rendez userdone;
u64 useruartbase;
static u32 useruarttype;
static Fdtinfo *bootinfo;

void
arm64processresume(void)
{
	Proc *up = externup();

	userprocessphase = 2;
	wakeup(&userdone);
	arm64uartputs("HARVEY-ARM64 USER-PROCESS PASS\n");
	/*
	 * The probe is finished.  It has no parent, so a clean exit would be
	 * taken for init shutting the machine down; die as a kernel process
	 * instead.  Looping here kept a PriNormal process permanently ready,
	 * which starved every lower-priority process in the system.
	 */
	up->kp = 1;
	pexit("user probe done", 0);
}

static void
userprocess(void *arg)
{
	Proc *p;
	u64 code, data, entry, stack, root, typeoff;

	USED(arg);
	p = externup();
	code = arm64physpage();
	data = arm64physpage();
	stack = arm64physpage();
	root = arm64mmuuserprocess(arm64mmukernelroot(), code, data, stack);
	if(code == 0 || data == 0 || stack == 0 || root == 0)
		panic("ARM64 user process address space failed");
	if(arm64mmuuserdevice(root, ARM64USERBASE+3*PGSZ,
	   useruartbase & ~(u64)(PGSZ-1)) < 0)
		panic("ARM64 user process UART map failed");
	if(arm64userloadelf(code, data, arm64userprobeelf,
	   sizeof(arm64userprobeelf), &entry) < 0)
		panic("ARM64 user process ELF load failed");
	typeoff = ARM64USERPROBEUARTTYPE - (ARM64USERBASE+PGSZ);
	if(typeoff > PGSZ-sizeof(u32))
		panic("ARM64 user process data offset failed");
	*(u32 *)(data+typeoff) = useruarttype;
	p->MMU.rootpa = root;
	arm64mmuswitch(root);
	userprocessphase = 1;
	arm64runprocessargs(entry, ARM64USERBASE+3*PGSZ,
	   1, ARM64USERBASE+2*PGSZ, ARM64USERBASE+3*PGSZ-512);
}

static void
startuserprocess(void)
{
	Proc *p;

	p = newproc();
	kstrdup(&p->user, eve);
	kstrdup(&p->text, "*arm64-user-probe*");
	p->noswap = 1;
	procpriority(p, PriNormal, 0);
#ifdef ARM64_PIN_USER
	if(sys->nmach > 1){
		p->mp = MACHP(0);
		p->wired = MACHP(0);
	}
#endif
#ifdef ARM64_AFFINITY
	if(sys->nmach > 1){
		p->mp = MACHP(0);
		p->wired = MACHP(0);
	}
#endif
	kprocchild(p, userprocess, nil);
	ready(p);
}

static void
initprocess(void *arg)
{
	Proc *p;

	USED(arg);
	p = externup();
	p->nerrlab = 0;
	spllo();
	p->slash = namec("#/", Atodir, 0, 0);
	pathclose(p->slash->path);
	p->slash->path = newpath("/");
	p->dot = cclone(p->slash);
	devtabinit();
	consoleuartinit(bootinfo);
	if(bootinfo != nil && bootinfo->nvirtio > 0){
		extern void ethervmmioinit(void);
		extern void ethermediumlink(void);

		ethervmmioinit();
		ethermediumlink();
		etherdevtab.reset();
		ipdevtab.reset();
	}
	/*
	 * RK356x board quirk: U-Boot may leave the watchdog running, and
	 * the PCIe PHY needs its power domain on.  Select the board from
	 * the device tree, not from the UART address, and take the WDT
	 * base from #P/devpnp's discovery.
	 */
	if(bootinfo != nil &&
	   (bootinfo->board == Fdtboardrk3566 ||
	    bootinfo->board == Fdtboardrk3568 ||
	    (bootinfo->board == Fdtboardunknown &&
	     useruartbase == 0xfe660000ULL)))
		rk356xlateinit(bootinfo);
	kproc("alarm", alarmkproc, nil);
#ifdef ARM64_TEST_USERENTRY_WINDOW
	{
		extern u64 arm64userentrywindow;

		arm64userentrywindow = 1;
	}
#endif
	arm64uartputs("HARVEY-ARM64 FILE-EXEC START\n");
	arm64runprocessargs(ARM64EXECSTUBENTRY, USTKTOP-512,
		1, USTKTOP-BIGPGSZ+288, USTKTOP-sizeof(Tos));
}

static void
startinitprocess(void)
{
	Proc *p;
	Segment *s;
	Page *code, *data, *stack;
	KMap *codeva, *datava, *stackva;
	u64 entry;
	char *path;
	char **argv;
	Tos *tos;

	p = newproc();
	p->pgrp = newpgrp();
	p->egrp = smalloc(sizeof(Egrp));
	p->egrp->r.ref = 1;
	p->fgrp = dupfgrp(nil);
	p->rgrp = newrgrp();
	p->procmode = 0640;
	kstrdup(&p->user, eve);
	kstrdup(&p->text, "*arm64-init*");
	p->noswap = 1;

	code = newpage(1, nil, ARM64EXECSTUBBASE, BIGPGSZ, -1);
	data = newpage(1, nil, ARM64EXECSTUBBASE+BIGPGSZ, BIGPGSZ, -1);
	stack = newpage(1, nil, USTKTOP-BIGPGSZ, BIGPGSZ, -1);
	if(code == nil || data == nil || stack == nil)
		panic("ARM64 init process page allocation failed");
	codeva = kmap(code);
	datava = kmap(data);
	if(arm64userloadelfpages(VA(codeva), VA(datava), BIGPGSZ,
	   ARM64EXECSTUBBASE, arm64execstubelf, sizeof(arm64execstubelf),
	   &entry) < 0 || entry != ARM64EXECSTUBENTRY)
		panic("ARM64 exec bootstrap ELF load failed");
	kunmap(codeva);
	kunmap(datava);

	s = newseg(SG_TEXT|SG_READ|SG_EXEC, ARM64EXECSTUBBASE, 1);
	s->flushme++;
	p->seg[0] = s;
	segpage(s, code);
	s = newseg(SG_DATA|SG_READ|SG_WRITE, ARM64EXECSTUBBASE+BIGPGSZ, 1);
	p->seg[1] = s;
	segpage(s, data);
	s = newseg(SG_STACK|SG_READ|SG_WRITE, USTKTOP-USTKSIZE,
		USTKSIZE/BIGPGSZ);
	p->seg[2] = s;
	segpage(s, stack);

	stackva = kmap(stack);
	path = (char *)(VA(stackva)+256);
	strcpy(path, "/boot/execstub");
	argv = (char **)(VA(stackva)+288);
	argv[0] = (char *)(USTKTOP-BIGPGSZ+256);
	argv[1] = nil;
	tos = (Tos *)(VA(stackva)+BIGPGSZ-sizeof(Tos));
	memset(tos, 0, sizeof(*tos));
	tos->cyclefreq = sys->cyclefreq;
	kunmap(stackva);
	procpriority(p, PriNormal, 0);
#ifdef ARM64_PIN_USER
	if(sys->nmach > 1){
		p->mp = MACHP(0);
		p->wired = MACHP(0);
	}
#endif
#ifdef ARM64_AFFINITY
	if(sys->nmach > 1){
		p->mp = MACHP(0);
		p->wired = MACHP(0);
	}
#endif
	kprocchild(p, initprocess, nil);
	ready(p);
}

extern u64 arm64bootarchbase;
extern u32 arm64bootarchsize;

static u32
le32(u8 *p)
{
	return (u32)p[0] | (u32)p[1]<<8 | (u32)p[2]<<16 | (u32)p[3]<<24;
}

/*
 * Register the programs from an external boot archive, replacing the
 * embedded copies with the same names.  The archive is reserved by
 * arm64main() before the page allocator starts.
 */
static int
bootarchive(void)
{
	u8 *base, *entry;
	u32 count, total, offset, size, i, n;
	char name[33];

	if(arm64bootarchbase == 0 || arm64bootarchsize < 24)
		return 0;
	base = (u8 *)(usize)arm64bootarchbase;
	if(memcmp(base, "O9BOOT01", 8) != 0)
		return 0;
	count = le32(base+12);
	total = le32(base+16);
	/* the table in devroot.c holds Nbootfiles-1 files (128) */
	if(count > 127 || total > arm64bootarchsize || 24 + count*48 > total)
		return 0;
	n = 0;
	for(i = 0; i < count; i++){
		entry = base + 24 + i*48;
		offset = le32(entry+32);
		size = le32(entry+36);
		if(offset > total || size > total-offset)
			continue;
		memmove(name, entry, 32);
		name[32] = 0;
		if(name[0] == 0)
			continue;
		setbootfile(name, base+offset, size);
		n++;
	}
	arm64uartputs("HARVEY-ARM64 BOOT-ARCHIVE ");
	arm64uartputs("PASS\n");
	USED(n);
	return 1;
}

static int
physseginit(Fdtinfo *info)
{
	extern int pnpsegattach(Physseg *);
	Physseg seg;
	u64 base, end;
	u32 i;
	int n;

	n = 0;
	memset(&seg, 0, sizeof seg);
	seg.attr = SG_PHYSICAL | SG_READ | SG_WRITE;
	seg.pgszi = -1;	/* addphysseg defaults to base pages */
	seg.attach = pnpsegattach;	/* only the device's claim holder */
	for(i = 0; i < info->ndev; i++){
		/*
		 * One segment per device, covering every window the node
		 * describes (fdtdevmap): a claim then maps the whole
		 * compound device in one go.
		 */
		if(fdtdevmap(&info->dev[i], &base, &end) == 0)
			continue;
		seg.name = info->dev[i].name;
		seg.pa = base;
		seg.size = end / BIGPGSZ;
		if(addphysseg(&seg) == 0)
			n++;
	}
	/*
	 * The DMA arena has no segment of its own: #P/dma hands each
	 * driver only the chunks it allocated (devpnp.c).
	 */
	if(arm64teeshmbase != 0 && arm64teeshmsize != 0){
		memset(&seg, 0, sizeof seg);
		seg.attr = SG_PHYSICAL | SG_READ | SG_WRITE | SG_CACHED;
		seg.pgszi = -1;
		seg.name = "teeshm";
		seg.pa = arm64teeshmbase;
		seg.size = arm64teeshmsize / BIGPGSZ;
		if(addphysseg(&seg) == 0)
			n++;
	}
	return n;
}

static void
pnpprobe(Fdtinfo *info)
{
	char *names[2];
	char buf[1024];
	Chan *root, *reg;
	Walkqid *walk;
	int n;

	if(info->ndev > 0){
		root = pnpdevtab.attach("");
		names[0] = info->dev[0].name;
		names[1] = "reg";
		walk = pnpdevtab.walk(root, nil, names, 2);
		if(walk == nil || walk->nqid != 2 || walk->clone == nil){
			if(walk != nil)
				free(walk);
			cclose(root);
			panic("ARM64 #P walk failed");
		}
		reg = walk->clone;
		free(walk);
		cclose(root);
		pnpdevtab.open(reg, OREAD);
		n = pnpdevtab.read(reg, buf, sizeof(buf), 0);
		cclose(reg);
		if(n < 2 || memcmp(buf, "0x", 2) != 0)
			panic("ARM64 #P reg read failed");
		arm64uartputs("HARVEY-ARM64 PNP PASS\n");
	}
	root = pnpdevtab.attach("");
	names[0] = "platform";
	walk = pnpdevtab.walk(root, nil, names, 1);
	if(walk == nil || walk->nqid != 1 || walk->clone == nil){
		if(walk != nil)
			free(walk);
		cclose(root);
		panic("ARM64 #P/platform walk failed");
	}
	reg = walk->clone;
	free(walk);
	cclose(root);
	pnpdevtab.open(reg, OREAD);
	n = pnpdevtab.read(reg, buf, sizeof(buf)-1, 0);
	cclose(reg);
	if(n <= 0)
		panic("ARM64 #P/platform read failed");
	buf[n] = 0;
	if(n < 6 || memcmp(buf, "board ", 6) != 0 ||
	   strstr(buf, "\nmodel ") == nil ||
	   strstr(buf, "\ncompatible ") == nil ||
	   strstr(buf, "\nram ") == nil ||
	   strstr(buf, "\nmemory ") == nil)
		panic("ARM64 #P/platform content failed");
	arm64uartputs("HARVEY-ARM64 PLATFORM PASS\n");
}

static void
dmaprobe(void)
{
	char *names[2];
	char buf[64];
	Chan *root, *c;
	Walkqid *walk;
	int n;

	if(arm64dmasize == 0)
		return;
	root = pnpdevtab.attach("");
	names[0] = "dma";
	names[1] = "avail";
	walk = pnpdevtab.walk(root, nil, names, 2);
	if(walk == nil || walk->nqid != 2 || walk->clone == nil){
		if(walk != nil)
			free(walk);
		cclose(root);
		panic("ARM64 #P/dma walk failed");
	}
	c = walk->clone;
	free(walk);
	cclose(root);
	pnpdevtab.open(c, OREAD);
	n = pnpdevtab.read(c, buf, sizeof(buf), 0);
	cclose(c);
	if(n < 2 || buf[0] == '0')
		panic("ARM64 #P/dma avail failed");
	arm64uartputs("HARVEY-ARM64 DMA-FS PASS\n");
}

static int
neverready(void *a)
{
	USED(a);
	return 0;
}

static int
userprocdone(void *a)
{
	USED(a);
	return userprocessphase == 2;
}

static Rendez smpidle[MACHMAX];

static void
worker(void *arg)
{
	int id;

	id = (usize)arg;
	if(id == 1){
		workerphase |= 1;
		while(workerphase != 3)
			sched();
		arm64uartputs("HARVEY-ARM64 SCHEDULER PASS\n");
		while(sys->ticks < 3)
			sched();
		arm64uartputs("HARVEY-ARM64 CLOCK PASS\n");
		{
			Chan *root;
			Walkqid *walk;
			char *name;

			root = rootdevtab.attach("");
			name = "dev";
			walk = rootdevtab.walk(root, nil, &name, 1);
			if(walk == nil || walk->nqid != 1 || walk->clone == nil ||
			   (walk->qid[0].type & QTDIR) == 0)
				panic("ARM64 root namespace walk failed");
			cclose(walk->clone);
			free(walk);
			cclose(root);
			arm64uartputs("HARVEY-ARM64 ROOT-WALK PASS\n");
		}
		pnpprobe(bootinfo);
		dmaprobe();
		ringprobe();
		virtio9pprobe();
		arm64uartputs("HARVEY-ARM64 BOOT-PROBES PASS\n");
		if(arm64ipiprobe() == 0)
			arm64uartputs("HARVEY-ARM64 IPI PASS\n");
		else
			arm64uartputs("HARVEY-ARM64 IPI FAIL\n");
		if(useruartbase != 0){
			startuserprocess();
			sleep(&userdone, userprocdone, nil);
		}
		startinitprocess();
	}else if(id >= 3){
		print("HARVEY-ARM64 CPU%d-SCHED PASS\n", machp()->machno);
		while(*(volatile u64 *)&machp()->ticks < 3)
			sched();
		print("HARVEY-ARM64 CPU%d-TIMER PASS\n", machp()->machno);
		for(;;)
			sleep(&smpidle[id < MACHMAX ? id : 0], neverready, nil);
	}else{
		workerphase |= 2;
	}
}

static void
startworker(int id)
{
	Proc *p;

	p = newproc();
	kstrdup(&p->user, eve);
	p->kp = 1;
	p->noswap = 1;
	procpriority(p, PriKproc, 0);
	if(id >= 3 && id - 2 < sys->nmach){
		p->mp = MACHP(id - 2);
		p->wired = MACHP(id - 2);
	}
	kprocchild(p, worker, (void *)(usize)id);
	ready(p);
}

void
arm64kernelstart(Fdtinfo *info)
{
	u64 freq;
	int i;

	__asm__ volatile("mrs %0, cntfrq_el0" : "=r"(freq));
	sys->cyclefreq = freq;
	machp()->online = 1;
	consuartputs = uartwrite;
	mallocinit();
	conf.npage = info->ramtotal / PGSZ;
	conf.upages = arm64physfreepages();
#ifdef ARM64_TEST_MULTIBANK
	print("ARM64 multibank: %llud of %llud pages free\n",
	      (uvlong)conf.upages, (uvlong)conf.npage);
#endif
	conf.nproc = 1000;
	conf.nimage = 64;
	eve = "root";
	procinit0();
	psinit(conf.nproc);
	initimage();
	/*
	 * Install %q and the arch-specific verbs.  sysawait() uses %q to
	 * quote the exit message it writes into the Plan 9 wait record;
	 * without this, every child's status comes back as the literal
	 * "%q%" and APEX's waitstatus() reports exit 1 for all processes.
	 * amd64 and riscv call this from main(); arm64 never did.
	 */
	fmtinit();
	printinit();
	timersinit();
	arm64virtio9pconfigure(info);
	useruartbase = info->uartbase;
	useruarttype = info->uarttype;
	bootinfo = info;
	devtabreset();
	physseginit(info);
	arm64pnpinit(info);
	addbootfile("init", (u8 *)arm64initelf, sizeof(arm64initelf));
	addbootfile("o9drvman", (u8 *)arm64o9drvmanelf, sizeof(arm64o9drvmanelf));
	addbootfile("o9xhci", (u8 *)arm64o9xhcielf, sizeof(arm64o9xhcielf));
	addbootfile("test-xhci", (u8 *)arm64testxhcielf,
		    sizeof(arm64testxhcielf));
	addbootfile("test-xhci1", (u8 *)arm64testxhci1elf,
		    sizeof(arm64testxhci1elf));
	addbootfile("test-audio", (u8 *)arm64testaudioelf,
		    sizeof(arm64testaudioelf));
	addbootfile("uartfs", (u8 *)arm64uartfself, sizeof(arm64uartfself));
	addbootfile("gpufs", (u8 *)arm64gpufself, sizeof(arm64gpufself));
	addbootfile("rgafs", (u8 *)arm64rgafself, sizeof(arm64rgafself));
	addbootfile("emmclog", (u8 *)arm64emmclogelf, sizeof(arm64emmclogelf));
	addbootfile("adrenofs", (u8 *)arm64adrenofself, sizeof(arm64adrenofself));
	addbootfile("iommutest", (u8 *)arm64iommutestelf,
		    sizeof(arm64iommutestelf));
	addbootfile("npufs", (u8 *)arm64npufself, sizeof(arm64npufself));
	addbootfile("gpiofs", (u8 *)arm64gpiofself, sizeof(arm64gpiofself));
	addbootfile("hubfs", (u8 *)arm64hubfself, sizeof(arm64hubfself));
	addbootfile("drvman", (u8 *)arm64drvmanelf, sizeof(arm64drvmanelf));
	addbootfile("i2cfs", (u8 *)arm64i2cfself, sizeof(arm64i2cfself));
	addbootfile("pmicfs", (u8 *)arm64pmicfself, sizeof(arm64pmicfself));
	addbootfile("rngfs", (u8 *)arm64rngfself, sizeof(arm64rngfself));
	addbootfile("touchfs", (u8 *)arm64touchfself, sizeof(arm64touchfself));
	addbootfile("wdtfs", (u8 *)arm64wdtfself, sizeof(arm64wdtfself));
	addbootfile("saradcfs", (u8 *)arm64saradcfself, sizeof(arm64saradcfself));
	addbootfile("tsadcfs", (u8 *)arm64tsadcfself, sizeof(arm64tsadcfself));
	addbootfile("pwmfs", (u8 *)arm64pwmfself, sizeof(arm64pwmfself));
	addbootfile("fanctl", (u8 *)arm64fanctlself, sizeof(arm64fanctlself));
	addbootfile("spifs", (u8 *)arm64spifself, sizeof(arm64spifself));
	addbootfile("sfcs", (u8 *)arm64sfcfself, sizeof(arm64sfcfself));
	addbootfile("mkdir", (u8 *)arm64mkdirelf, sizeof(arm64mkdirelf));
	addbootfile("mount", (u8 *)arm64mountelf, sizeof(arm64mountelf));
	addbootfile("mount9", (u8 *)arm64mount9elf, sizeof(arm64mount9elf));
	addbootfile("netexport", (u8 *)arm64netexportelf, sizeof(arm64netexportelf));
	addbootfile("disvm", (u8 *)arm64disvmelf, sizeof(arm64disvmelf));
	if(sizeof(arm64d8elf) > 1)	/* build/arm64-v8/d8 */
		addbootfile("d8", (u8 *)arm64d8elf, sizeof(arm64d8elf));
	addbootfile("hello.dis", (u8 *)arm64hellodis, sizeof(arm64hellodis));
	addbootfile("test.dis", (u8 *)arm64testdis, sizeof(arm64testdis));
	addbootfile("test2.dis", (u8 *)arm64test2dis, sizeof(arm64test2dis));
	addbootfile("test3.dis", (u8 *)arm64test3dis, sizeof(arm64test3dis));
	addbootfile("test4.dis", (u8 *)arm64test4dis, sizeof(arm64test4dis));
	addbootfile("test5.dis", (u8 *)arm64test5dis, sizeof(arm64test5dis));
	addbootfile("test6.dis", (u8 *)arm64test6dis, sizeof(arm64test6dis));
	addbootfile("test7.dis", (u8 *)arm64test7dis, sizeof(arm64test7dis));
	addbootfile("test8.dis", (u8 *)arm64test8dis, sizeof(arm64test8dis));
	addbootfile("test9.dis", (u8 *)arm64test9dis, sizeof(arm64test9dis));
	addbootfile("test10.dis", (u8 *)arm64test10dis, sizeof(arm64test10dis));
	addbootfile("test11.dis", (u8 *)arm64test11dis, sizeof(arm64test11dis));
	addbootfile("test12.dis", (u8 *)arm64test12dis, sizeof(arm64test12dis));
	addbootfile("test13.dis", (u8 *)arm64test13dis, sizeof(arm64test13dis));
	addbootfile("test14.dis", (u8 *)arm64test14dis, sizeof(arm64test14dis));
	addbootfile("test15.dis", (u8 *)arm64test15dis, sizeof(arm64test15dis));
	addbootfile("test16.dis", (u8 *)arm64test16dis, sizeof(arm64test16dis));
	addbootfile("test17.dis", (u8 *)arm64test17dis, sizeof(arm64test17dis));
	/* 32-bit Limbo commands, for test17's `load` */
	addbootfile("echo.dis", (u8 *)arm64cmdechodis, sizeof(arm64cmdechodis));
	addbootfile("ls.dis", (u8 *)arm64cmdlsdis, sizeof(arm64cmdlsdis));
	addbootfile("cat.dis", (u8 *)arm64cmdcatdis, sizeof(arm64cmdcatdis));
	addbootfile("wc.dis", (u8 *)arm64cmdwcdis, sizeof(arm64cmdwcdis));
	addbootfile("date.dis", (u8 *)arm64cmddatedis, sizeof(arm64cmddatedis));
	addbootfile("test18.dis", (u8 *)arm64test18dis, sizeof(arm64test18dis));
	addbootfile("test20.dis", (u8 *)arm64test20dis, sizeof(arm64test20dis));
	addbootfile("test21.dis", (u8 *)arm64test21dis, sizeof(arm64test21dis));
	addbootfile("test22.dis", (u8 *)arm64test22dis, sizeof(arm64test22dis));
	addbootfile("test23.dis", (u8 *)arm64test23dis, sizeof(arm64test23dis));
	addbootfile("test24.dis", (u8 *)arm64test24dis, sizeof(arm64test24dis));
	addbootfile("test25.dis", (u8 *)arm64test25dis, sizeof(arm64test25dis));
	addbootfile("test26.dis", (u8 *)arm64test26dis, sizeof(arm64test26dis));
	addbootfile("test27.dis", (u8 *)arm64test27dis, sizeof(arm64test27dis));
	/*
	 * /boot staging for the Dis commands: the library modules (and an
	 * ls) with their /dis/... PATH constants rewritten to /boot/...
	 * test18 runs these; test20 runs the stock modules from a 9P /dis.
	 */
	addbootfile("boot-ls.dis", (u8 *)arm64bootlsdis, sizeof(arm64bootlsdis));
	addbootfile("bufio.dis", (u8 *)arm64bootbufiodis, sizeof(arm64bootbufiodis));
	addbootfile("readdir.dis", (u8 *)arm64bootreaddirdis, sizeof(arm64bootreaddirdis));
	addbootfile("string.dis", (u8 *)arm64bootstringdis, sizeof(arm64bootstringdis));
	addbootfile("arg.dis", (u8 *)arm64bootargdis, sizeof(arm64bootargdis));
	addbootfile("daytime.dis", (u8 *)arm64bootdaytimedis, sizeof(arm64bootdaytimedis));
	addbootfile("test19.dis", (u8 *)arm64test19dis, sizeof(arm64test19dis));
	addbootfile("usbpower", (u8 *)arm64usbpowerelf, sizeof(arm64usbpowerelf));
	addbootfile("rc", (u8 *)arm64rcelf, sizeof(arm64rcelf));
	addbootfile("echo", (u8 *)arm64echoelf, sizeof(arm64echoelf));
	addbootfile("cat", (u8 *)arm64catelf, sizeof(arm64catelf));
	addbootfile("b64", (u8 *)arm64b64elf, sizeof(arm64b64elf));
	addbootfile("ls", (u8 *)arm64lself, sizeof(arm64lself));
	addbootfile("rtc", (u8 *)arm64rtcelf, sizeof(arm64rtcelf));
	addbootfile("peek", (u8 *)arm64peekelf, sizeof(arm64peekelf));
	addbootfile("touchtest", (u8 *)arm64touchtestelf, sizeof(arm64touchtestelf));
	addbootfile("emmc", (u8 *)arm64emmcelf, sizeof(arm64emmcelf));
	addbootfile("displaytest", (u8 *)arm64displaytestelf,
		    sizeof(arm64displaytestelf));
#ifdef ARM64_EMBED_LKL
	addbootfile("lklboot", (u8 *)arm64lklbootelf,
		    sizeof(arm64lklbootelf));
#endif
	addbootfile("rcmain", (u8 *)arm64rcmain, sizeof(arm64rcmain));
#ifdef ARM64_EMBED_GEFS
	addbootfile("emmcfs", (u8 *)arm64emmcfs, sizeof(arm64emmcfs));
	addbootfile("ext2srv", (u8 *)arm64ext2srvelf, sizeof(arm64ext2srvelf));
	addbootfile("gmacfs", (u8 *)arm64gmacfself, sizeof(arm64gmacfself));
	addbootfile("provision", (u8 *)arm64provisionelf,
		    sizeof(arm64provisionelf));
	addbootfile("bigtest", (u8 *)arm64bigtestelf, sizeof(arm64bigtestelf));
	addbootfile("gefs", (u8 *)arm64gefs, sizeof(arm64gefs));
#endif
	bootarchive();
	arm64uartputs("HARVEY-ARM64 DEVICE-RESET PASS\n");
	pageinit();
	{
		Page *p;

		p = pgalloc(PGSZ, 0);
		if(p == nil)
			panic("ARM64 page allocator failed");
		pgfree(p);
	}
	arm64uartputs("HARVEY-ARM64 PAGE-ALLOC PASS\n");
	/*
	 * VOP2 scanout and DW-HDMI.  The display engine needs the IOMMU
	 * table and a physical framebuffer, so this has to run after the
	 * page allocator, not with the other device-tree probes.
	 */
#ifndef ARM64_NO_DISPLAY
	rkiommuinit(info);
	if(vop2init(info) < 0)
		arm64uartputs("HARVEY-ARM64 DISPLAY FAIL\n");
	else
		arm64uartputs("HARVEY-ARM64 DISPLAY PASS\n");
#endif
	qcsmmuinit(info);
	arm64clockready();
	arm64smpinit(info);
	startworker(1);
	startworker(2);
	for(i = 3; i < 3 + sys->nmach - 1; i++)
		startworker(i);
	schedinit();
	panic("ARM64 scheduler returned");
}
