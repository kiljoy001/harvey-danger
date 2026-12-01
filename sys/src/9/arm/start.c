/*
 * This file is part of the Harvey operating system. It is subject to the
 * GNU GPL v2 in the top-level LICENSE.gpl file.
 *
 * Kernel start-up, in the order the shared port layer expects:
 * allocator, process table, console, clock, devices, page cache, and
 * then the first kernel process handed to the scheduler.
 */
#include "u.h"
#include "../port/lib.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"
#include "arm.h"
#include "ureg.h"
#include "touch.h"
#include "hwguard.h"

enum {
#ifdef BOARD_GOYAVE
	/* Stay below the SMEM/modem carve-outs at 0x87800000 until the
	 * allocator knows about the reserved regions. */
	Ramsize = 120 * MiB,
#else
	Ramsize = 512 * MiB,
#endif
};

static int portclock;

/*
 * User address space self-test: map one page at a user virtual address
 * and read it back through the process page table.
 */
static void
mmuprobe(void)
{
	Proc *up;
	Page *pg;
	u8 *k, *u;
	int ok;

	up = externup();
	arm32mark(StMmuprobe);
	pg = newpage(1, nil, 0, PGSZ, -1);
	if(pg == nil){
		diag("mmu user map FAILED (no page)\n");
		return;
	}
	k = KADDR(pg->pa);
	memset(k, 0x5a, PGSZ);
	arm32mark(StMmuPage);
	mmuput(0x10000000, pg, PTEVALID|PTEWRITE);
	arm32mark(StMmuMap);

	arm32mmuswitch(up->MMU.mmul1pa);
	arm32mark(StMmuSw);
	u = (u8*)0x10000000;
	ok = u[0] == 0x5a && u[PGSZ/2] == 0x5a && u[PGSZ-1] == 0x5a;
	arm32mark(StMmuRead);
	arm32mmuswitch(0);
	arm32mark(StMmuBack);
	USED(ok);

	diag("mmu user map %s\n", ok? "ok": "FAILED");
}

extern u8 arm32bootelf_start[], arm32bootelf_end[];
extern u8 arm32initelf_start[], arm32initelf_end[];
void arm32registerbootfiles(void) __attribute__((weak));

static Queue *consolekbdq;

static void
consoleuartpoll(void)
{
	char buf[32];
	int c, n;

	if(consolekbdq == nil)
		return;
	n = 0;
	while(n < (int)sizeof(buf) && (c = uartgetc()) > 0)
		buf[n++] = c;
	if(n > 0)
		consinput(buf, n);
}

static void
consoleuartinit(void)
{
	consolekbdq = qopen(4 * 1024, 0, nil, nil);
	if(consolekbdq == nil)
		return;
	addkbdq(consolekbdq, -1);
	addclock0link(consoleuartpoll, 20);
}

#ifdef ARM32TESTCONS
/*
 * Build-only: both a clock callback (timer interrupt, as the console input
 * echo runs) and the boot process print at the same time.  ilock() is
 * supposed to keep interrupts out of the console critical section; while it
 * does not, the callback spins on the console lock the interrupted print
 * holds and the machine freezes mid-line.
 */
static void
consirqtick(void)
{
	print("irq-echo\n");
}

static void
constest(void)
{
	u64 s, hz;

	addclock0link(consirqtick, 5);
	s = fastticks(&hz);
	while(fastticks(&hz) - s < 3 * hz){
		print("cons test line, a long line of text so the window is wide "
			"enough to be hit by the clock: abcdefghijklmnopqrstuvwxyz\n");
		microdelay(200);
	}
	print("cons: survived\n");
}
#endif

#ifdef ARM32TESTSTACK
/*
 * A separate frame, so the canary check runs on return.  (In userprobe
 * itself the check would never run: that function enters user mode and does
 * not return.)
 */
static void __attribute__((noinline, no_sanitize("undefined")))
stackseed(void)
{
	volatile int i = 8;
	char buf[8];

	buf[i] = 1;	/* seeded stack smash: first canary byte */
	print("stack seed: %d\n", buf[0]);
}
#endif

/*
 * Load the embedded ELF32 program into this process and enter user mode.
 * It is linked at 0x10000, gets a stack page at USTKTOP, calls an invalid
 * syscall and then exits(0).
 */
static void
userprobe(void *arg)
{
	Proc *up;
	u32 entry, sp, n;

	USED(arg);
	up = externup();

	/*
	 * Root namespace.  The resource groups are created with the
	 * process; namec("#/") itself needs up->pgrp, so they cannot be
	 * set up here.
	 */
	if(up->slash == nil){
		up->slash = namec("#/", Atodir, 0, 0);
		pathclose(up->slash->path);
		up->slash->path = newpath("/");
	}
	if(up->dot == nil)
		up->dot = cclone(up->slash);
	/*
	 * Device init routines run in the first process, after the root
	 * namespace exists.  devramfs needs raminit() before its attach
	 * chan has a valid qid, and the other devices follow the same
	 * plan as amd64/aarch64.
	 */
	devtabinit();
#ifdef ARM32TESTCONS
	constest();
#endif
#ifdef ARM32TOUCHDIAG
	touchdiag();
#endif
#if defined(ARM32TOUCH) && defined(BOARD_GOYAVE)
	/* The interrupt-driven #P touch driver: GPIO82 level-low, the vendor
	 * packet read in a bottom half, packet queue in #P. */
	touchstart();
#endif
#ifdef ARM32TESTPROF
	/*
	 * The profiling clock's exact call with no trap frame, then real
	 * ticks: both used to fault at USTKTOP-28 (profclock wrote the Tos
	 * with no user stack segment) and panic.
	 */
	{
		ulong t0;

		proftest();
		print("prof: nil-Ureg profiling tick survived\n");
		t0 = sys->ticks;
		spllo();	/* splx(0) would also clear the mode bits */
		while(sys->ticks - t0 < 25)
			microdelay(1000);
		{
			ulong d = (ulong)(sys->ticks - t0);

			print("prof: %lud ticks survived\n", d);
		}
	}
#endif
#ifdef ARM32USBPROBE
	usbprobe();
#endif
#if defined(ARM32USBGADGET) && defined(BOARD_GOYAVE)
	/* Power/clock/reset, core init, fake SET_CONFIGURATION; no connect. */
	usbgadgetstart();
#endif
#if defined(BOARD_GOYAVE) && defined(ARM32WATCHDOG)
	/* Opt-in only: ARM32WATCHDOG=1.  The default image must not arm the
	 * hang watchdog until the kick/magic are proven on hardware. */
	if(arm32watchdoginit() == 0){
#ifdef ARM32TESTHANG
		arm32hangtest();
#endif
	}
#endif
#if defined(ARM32TESTREBOOTDL) && defined(BOARD_GOYAVE)
	arm32rebootdltest();
#endif
#ifdef ARM32TESTTOUCHPOLL
	touchpoll(0, 6);
#endif
#ifdef ARM32TESTTOUCHIRQ
#ifndef ARM32TOUCHDIAG
	/* Virt has no touch chip: force the same SPI 35 and show the GIC
	 * dispatch reaching touchirq().  The GPIO accesses are caught by
	 * the abort guard. */
	touchirqtest();
#endif
#endif
#ifdef ARM32TESTGUARD
	hwguardtest();
	{
		Proc *up = externup();
		print("guard: sleep\n");
		tsleep(&up->sleep, return0, 0, 50);
		print("guard: sleep ok\n");
	}
#endif
	/*
	 * Run the bootstrap: it execs /boot/init from the root namespace,
	 * so the whole exec path is exercised on every boot.
	 */
#ifdef ARM32TESTTODJUMP
	/* The goyave fastticks jump is 2^32 AON ticks = 2^17 s; force the
	 * tod offset and the counter the same way, once, before init. */
	todtestjump(131072000000000LL);
	arm32testfastjump((u64)131072 * arm32timerfreq());
#endif
	arm32mark(StUserprobe);
	trace('K');
	n = arm32bootelf_end - arm32bootelf_start;
	entry = arm32elfload(arm32bootelf_start, n, &sp);
	if(entry == 0){
		diag("elf: load FAILED\n");
		return;
	}
	diag("elf: entry %p sp %p image %d bytes\n", entry, sp, (int)n);
#if ARM32DIAG
	diag("user: entry %p sp %p kzero %p ktzero %p ustktop %p utzero %p\n",
		entry, sp, (u32)KZERO, (u32)KTZERO, (u32)USTKTOP, (u32)UTZERO);
	diag("user: dbgreg %p mmu %p schedpc %p schedsp %p\n",
		up->dbgreg, up->MMU.mmul1pa, up->sched.pc, up->sched.sp);
#ifdef ARM32_DIAGSPIN
	{
		volatile u64 nspin;
		for(nspin = 0; nspin < 3000000000ULL; nspin++)
			;
	}
#endif
#endif
	up->kp = 0;
	kstrdup(&up->user, eve);
	procpriority(up, PriNormal, 0);
	arm32mmuswitch(up->MMU.mmul1pa);
	arm32mark(StEnteruser);
	trace('L');
#ifdef ARM32TESTUBSAN
	{
		volatile int a = 0x7fffffff;
		int b;

		b = a + 1;
		print("ubsan seed: %d + 1 = %d\n", (int)a, b);
	}
#endif
#ifdef ARM32TESTSTACK
	stackseed();
#endif
#ifdef ARM32TESTPOOL
	{
		u8 *p;

		p = malloc(32);
		p[0] = 0x5a;
		free(p);
		print("pool seed: free byte %#x (want 0x55)\n", p[0]);
		p = malloc(16);
		free(p);
		free(p);	/* seeded double free: the header guard panics */
	}
#endif
#ifdef ARM32FAULTDIAG
	arm32setentry("first user", entry);
#endif
	arm32enteruser(entry, sp);
	diag("elf: returned from user mode\n");
}

#if ARM32DIAG
/*
 * A process that never yields: with clock-driven preemption it must
 * still be interrupted so ready processes get the CPU.
 */
static void
kspin(void *arg)
{
	volatile u32 n = 0;
	u32 lastt;

	USED(arg);
	lastt = 0;
	for(;;){
		n++;
		if(!arm32hwtimer())
			arm32pollclock();
		USED(lastt);
	}
}
#endif

static void
ktest(void *arg)
{
	Proc *up = externup();
	int i;

	arm32mark(StKtest);
	trace('A');		/* ktest entered */
	USED(arg);
	mmuprobe();
	trace('G');
#if ARM32DIAG
	{
		Chan *c;
		u8 hdr[4];
		int n;

		if(waserror()){
			diag("devroot: error '%s'\n", up->errstr);
		} else {
			trace('B');
			up->slash = namec("#/", Atodir, 0, 0);
			trace('C');
			pathclose(up->slash->path);
			up->slash->path = newpath("/");
			up->dot = cclone(up->slash);
			trace('D');
			arm32mark(StDevroot);
			c = namec("/boot/init", Aopen, OREAD, 0);
			trace('E');
			n = c->dev->read(c, hdr, sizeof hdr, 0);
			trace('F');
			trace('a');
			diag("x");
			trace('b');
			diag("y\n");
			trace('c');
			diag("n=%d\n", n);
			trace('d');
			cclose(c);
			trace('e');
			poperror();
			trace('f');
		}
	}
#endif
	trace('H');
	for(i = 0; i < 3; i++){
		arm32mark(StLoop);
		diag("arm32: loop %d pid %d ticks %lud\n",
			i, up->pid, (ulong)sys->ticks);
		arm32mark(StSleep);
		trace('I');
		tsleep(&up->sleep, return0, 0, 100);
		arm32mark(StWoke);
		trace('J');
		diag("arm32: woke %d ticks %d\n", i, (int)sys->ticks);
	}
	/* Ends with exits(0) from user mode. */
	userprobe(nil);
	diag("arm32: user probe returned\n");
}

void
arm32kernelinit(void)
{
	Proc *p;

	arm32physinit(PHYSDRAM + Ramsize);
	conf.npage = Ramsize / PGSZ;
	conf.ialloc = 64 * MiB;
	conf.upages = arm32physfreepages();
	conf.nproc = 64;
	conf.nimage = 32;
	eve = "root";

	diag("arm32: physinit done npage %lud upages %lud\n",
		conf.npage, conf.upages);

	procinit0();
	/*
	 * Install the %q quote verb before any child status is formatted;
	 * without this every wait record reads back as the literal "%q%".
	 */
	fmtinit();
	printinit();
	diag("arm32: printinit done\n");
	timersinit();
	psinit(conf.nproc);
	initimage();
	diag("arm32: psinit done\n");
	links();

	devtabreset();
	if(arm32registerbootfiles != nil)
		arm32registerbootfiles();
	else
		addbootfile("init", arm32initelf_start,
			arm32initelf_end - arm32initelf_start);
	diag("arm32: devtabreset done\n");
	pageinit();
	consoleuartinit();
	diag("arm32: pageinit done\n");

	/*
	 * From here the timer interrupt belongs to the port clock: it
	 * updates sys->ticks and runs expired timers.
	 */
	portclock = 1;
	arm32setportclock(portclock);

	setmachsched(machp());
	diag("arm32: sched %p label %p/%p\n", machp()->sch,
		(void*)machp()->sched.sp, (void*)machp()->sched.pc);

	p = newproc();
	p->kp = 1;
	p->noswap = 1;
	/*
	 * This process will exec /boot/init, so it needs the resource
	 * groups execac() and namec() expect.  kproc() sets a pgrp for
	 * kernel processes; newproc() does not.
	 */
	p->pgrp = newpgrp();
	p->fgrp = dupfgrp(nil);
	p->rgrp = newrgrp();
	p->egrp = smalloc(sizeof(Egrp));
	p->egrp->r.ref = 1;
	kprocchild(p, ktest, nil);
	ready(p);

#if ARM32DIAG
	p = newproc();
	p->kp = 1;
	p->noswap = 1;
	procpriority(p, PriNormal, 0);
	kprocchild(p, kspin, nil);
	ready(p);
#endif


	diag("arm32: starting scheduler\n");
	arm32stage = "schedinit";
	arm32mark(StSchedinit);
	schedinit();
}
