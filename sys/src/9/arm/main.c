/*
 * This file is part of the Harvey operating system. It is subject to the
 * license terms of the GNU GPL v2 in LICENSE.gpl found in the top-level
 * directory of this distribution at http://www.gnu.org/licenses/gpl-2.0.txt
 *
 * ARMv7-A QEMU "virt" bring-up: console, vectors, GIC and generic timer.
 */
#include "u.h"
#include "../port/lib.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"
#include "ureg.h"
#include "fdt.h"
#include "arm.h"
#include "context.h"


enum {
	GiccIar		= 0x00c,
	GiccEoir	= 0x010,

	Timerirq	= TIMERIRQ,
	Tickhz		= 100,
};

#define gicc(r)	(*(volatile u32*)((u32)GICC + (r)))

volatile u32 ticks;

extern void (*consuartputs)(char *, int);

/*
 * Context switch self-test: two coroutines trade control through the
 * primitive the shared scheduler will use.
 */
static Label bootlabel, alabel, blabel;
static u8 astack[8192] __attribute__((aligned(8)));
static u8 bstack[8192] __attribute__((aligned(8)));
static volatile int phase;

static void
taska(void)
{
	phase = 1;
	if(slim_setlabel(&alabel) == 0)
		gotolabel(&blabel);
	if(phase != 2)
		diag("arm32: context switch FAILED\n");
	else
		diag("arm32: context switch ok\n");
	phase = 3;
	gotolabel(&bootlabel);
}

static void
taskb(void)
{
	if(phase != 1)
		diag("arm32: context order FAILED\n");
	phase = 2;
	gotolabel(&alabel);
}

static void
contextprobe(void)
{
	phase = 0;
	labelstart(&alabel, taska, astack + sizeof(astack));
	labelstart(&blabel, taskb, bstack + sizeof(bstack));
	if(slim_setlabel(&bootlabel) == 0)
		gotolabel(&alabel);
	if(phase != 3)
		diag("arm32: context probe did not return\n");
}

static void
putdec(u32 v)
{
	static u32 pow10[] = {
		1000000000, 100000000, 10000000, 1000000, 100000,
		10000, 1000, 100, 10, 1,
	};
	int i, d, started;

	started = 0;
	for(i = 0; i < 10; i++){
		d = 0;
		while(v >= pow10[i]){
			v -= pow10[i];
			d++;
		}
		if(d || started || i == 9){
			uartputc('0' + d);
			started = 1;
		}
	}
}

static void
puthex(u32 v)
{
	static char hex[] = "0123456789abcdef";
	int i;

	for(i = 28; i >= 0; i -= 4)
		uartputc(hex[(v >> i) & 0xf]);
}

void
printk(char *fmt, ...)
{
	__builtin_va_list ap;
	char *s;
	u32 v;

	__builtin_va_start(ap, fmt);
	for(; *fmt; fmt++){
		if(*fmt != '%'){
			uartputc(*fmt);
			continue;
		}
		fmt++;
		/* skip Plan 9 length/format modifiers: %lud, %lux */
		while(*fmt == 'l' || *fmt == 'u')
			fmt++;
		switch(*fmt){
		case 'd':
		case 'u':
			putdec(__builtin_va_arg(ap, u32));
			break;
		case 'x':
		case 'p':
			v = __builtin_va_arg(ap, u32);
			puthex(v);
			break;
		case 's':
			s = __builtin_va_arg(ap, char*);
			putstr(s);
			break;
		case 'c':
			uartputc(__builtin_va_arg(ap, int));
			break;
		case '%':
			uartputc('%');
			break;
		default:
			uartputc('%');
			uartputc(*fmt);
			break;
		}
	}
	__builtin_va_end(ap);
}

void
arm32irqhandler(void)
{
	Proc *up;
	u32 id;
	int clock;

	id = gicc(GiccIar) & 0x3ff;
	if(id >= 1020)			/* spurious */
		return;

	clock = 0;
	if(id == Timerirq){
		clock = 1;
		arm32timerack();
		arm32clocktick();
		/* No-op until the goyave watchdog is armed. */
		arm32watchdogtick();
		if(arm32portclock())
			arm32timerirq();
		else {
			arm32timerprobe();
			ticks++;
			/* Open on goyave: with the timer enabled the main
			 * thread stops at the first IRQ return; the ISR
			 * itself runs (these lines print).  Masking the
			 * IRQ lets the port layer run to splprobe, so the
			 * fault is in the vector/return path. */
			if(ticks <= 3 || ticks == 100)
				diag("arm32: irq %d\n", ticks);
		}
	}
#if defined(ARM32TESTTOUCHIRQ) || defined(ARM32TOUCH)
	if(id == touchirqid())
		touchirq();
#endif
#if defined(ARM32USBNUM) && defined(BOARD_GOYAVE)
	if(id == usbgrxid())
		usbgrxirq();
#endif
	gicc(GiccEoir) = id;

	/*
	 * Preempt on the way out of the clock interrupt, after the EOI.
	 * hzclock() has set delaysched if another process should run; the
	 * scheduler resumes this handler when this process is next chosen.
	 */
	if(clock){
		up = machp()->externup;
		if(up != nil && up->delaysched && up->state == Running)
			sched();
	}
}

void
arm32unexpected(u32 pc)
{
	printk("arm32: unexpected exception at %p\n", pc);
	hardhalt();
}

char *arm32stage = "boot";

/*
 * Breadcrumb ring.  The panel is the only output channel, so the fault
 * dump prints the last eight stage codes as eight letters; the source
 * order below is the legend (a = boot, b = schedinit, ...).  Typing one
 * line at the panel is then enough to locate a fault exactly.
 */
static u8 arm32marks[8];
static u32 arm32markix;

/* A character on the panel, no newline: a breadcrumb that survives a
 * hang (the fault dump cannot, because a hang never faults). */
void
arm32trace(char c)
{
	uartputc(c);
}

void
arm32mark(int st)
{
	static int last = -1;

	/* Collapse repeats: polling marks itself on every call and would
	 * otherwise flood the ring with one code. */
	if(st == last)
		return;
	last = st;
	arm32marks[arm32markix++ % nelem(arm32marks)] = 'a' + st;
}

/*
 * A kernel fault is a port bug: print enough state to find it without
 * another flash cycle.  The stack dump is the important part: the return
 * addresses in it identify the call chain.
 */
void
arm32faultdump(u32 pc, u32 far)
{
	u32 *sp, w;
	Proc *up;
	int i, n;

	up = machp()->externup;
	printk("F1 ");
	for(i = 0; i < nelem(arm32marks); i++){
		w = arm32marks[(arm32markix + i) % nelem(arm32marks)];
		uartputc(w ? w : '-');
	}
	printk("\n");
	printk("F2 pc %ux far %ux dfsr %ux ifar %ux\n",
		pc, far, arm32dfsr(), arm32ifar());
	printk("F3 sp %ux lr %ux up %ux\n",
		arm32sp(), arm32lr(), up);

	/* Only kernel addresses: those are the return addresses. */
	sp = (u32*)arm32sp();
	printk("F4");
	for(i = 0, n = 0; i < 48 && n < 6; i++){
		w = sp[i];
		if(w >= 0x80000000 && w < 0x80300000){
			printk(" %ux", w);
			n++;
		}
	}
	printk("\n");
}

#ifdef ARM32FAULTDIAG
/*
 * Build-only: the last path that installed a user pc.  There is no user
 * notify in this port yet; the paths are the first entry from userprobe,
 * exec, a fork return, and a syscall return.
 */
char *arm32entrywhy = "boot";
u32 arm32entrypc;

void
arm32setentry(char *why, u32 pc)
{
	arm32entrywhy = why;
	arm32entrypc = pc;
}

/*
 * The full trap frame at a failed user fault.  This is what the next
 * hardware photo has to show: the fault type, the Ureg, the saved user
 * mode, the process and syscall, the last pc writer, and the interrupt
 * lock depth.  Short lines so the tablet screen does not scroll.
 */
static void
faultreport(Ureg *u, u32 far, int ftype)
{
	Proc *up = externup();
	Lock *ll;
	u32 cpsr;
	char *why;

	__asm__ volatile("mrs %0, cpsr" : "=r"(cpsr));
	why = arm32entrywhy != nil ? arm32entrywhy : "?";
	ll = up != nil ? up->lastilock : nil;
#ifdef ARM32TESTTOUCHIRQ
	/* Keep the touch IRQ proof on the first line of the fault dump: the
	 * watch lines above scroll off the 16-line panel. */
	print("fault: touch irq %d pkts %d\n", touchirqcount(),
		touchpktcount());
#endif
	print("fault: type %s far %#x pc %#x\n",
		ftype == FT_EXEC ? "exec" :
			ftype == FT_WRITE ? "write" : "read",
		far, u != nil ? u->pc : 0);
	print("fault: pid %d state %d psstate %s scallnr %ud\n",
		up != nil ? up->pid : -1, up != nil ? up->state : -1,
		up != nil && up->psstate != nil ? up->psstate : "?",
		up != nil ? up->scallnr : 0);
	print("fault: ureg pc %#x lr %#x sp %#x psr %#x\n",
		u != nil ? u->pc : 0, u != nil ? u->lr : 0,
		u != nil ? u->sp : 0, u != nil ? u->psr : 0);
	print("fault: ureg mode %#x cpsr %#x mode %#x\n",
		u != nil ? u->psr & 0x1f : 0, cpsr, cpsr & 0x1f);
	print("fault: r0 %#x r1 %#x r2 %#x r3 %#x\n",
		u != nil ? u->r0 : 0, u != nil ? u->r1 : 0,
		u != nil ? u->r2 : 0, u != nil ? u->r3 : 0);
	print("fault: r4 %#x r5 %#x r6 %#x r7 %#x\n",
		u != nil ? u->r4 : 0, u != nil ? u->r5 : 0,
		u != nil ? u->r6 : 0, u != nil ? u->r7 : 0);
	print("fault: r8 %#x r9 %#x r10 %#x r11 %#x r12 %#x\n",
		u != nil ? u->r8 : 0, u != nil ? u->r9 : 0,
		u != nil ? u->r10 : 0, u != nil ? u->r11 : 0,
		u != nil ? u->r12 : 0);
	print("fault: entry %s pc %#x\n", why, arm32entrypc);
	print("fault: ilock %d nlocks %d lastilock %#p\n",
		machp()->ilockdepth, up != nil ? up->nlocks : -1, ll);
	if(ll != nil)
		print("fault: lock isilock %d pl %#x key %#x\n",
			ll->isilock, ll->pl, ll->key);
}
#endif

/*
 * Demand paging: hand the fault to the port's fault(), which finds the
 * segment, allocates a page and calls back into mmuput().
 */
static void
dofault(u32 far, u32 pc, int ftype, int user, Ureg *u)
{
	if(fault(far, pc, ftype) < 0){
		print("arm32: %s %s fault addr %p pc %p\n",
			user ? "user" : "kernel",
			ftype == FT_EXEC ? "exec" :
				ftype == FT_WRITE ? "write" : "read",
			far, pc);
		if(!user){
			arm32faultdump(pc, far);
			panic("kernel fault");
		}
#ifdef ARM32FAULTDIAG
		faultreport(u, far, ftype);
#endif
		pexit("fault", 1);
	}
#if ARM32DIAG
	arm32walk("pf", far);
#endif
}

/* A fault taken in user mode: u is the interrupted register set. */
void
arm32pagefault(Ureg *u, int exec)
{
	u32 far;
	int ftype;

	if(exec){
		far = u->pc;
		ftype = FT_EXEC;
	}else{
		far = arm32dfar();
		ftype = (arm32dfsr() & (1U<<11)) ? FT_WRITE : FT_READ;
	}
#if ARM32DIAG
	diag("user fault: far %p pc %p sp %p r0 %p r1 %p r2 %p r3 %p lr %p psr %x\n",
		far, u->pc, u->sp, u->r0, u->r1, u->r2, u->r3, u->lr, u->psr);
#endif
	dofault(far, u->pc, ftype, 1, u);
}

/* A fault taken in kernel mode: only the pc and the kind are available. */
void
arm32kernfault(u32 pc, int exec)
{
	u32 far;
	int ftype;

	if(exec){
		far = pc;
		ftype = FT_EXEC;
	}else{
		far = arm32dfar();
		ftype = (arm32dfsr() & (1U<<11)) ? FT_WRITE : FT_READ;
	}
	if(hwfault(far))
		return;
	dofault(far, pc, ftype, 0, nil);
}

static void
spin(u32 n)
{
	volatile u32 i;

	/* The clock is polled on goyave (no timer interrupt exists), so
	 * the busy loop is also where probe ticks come from. */
	for(i = 0; i < n; i++)
		arm32pollclock();
}

/* A spin that does not advance the clock: used to test masking. */
static void
spinraw(u32 n)
{
	volatile u32 i;

	for(i = 0; i < n; i++)
		;
}

/*
 * Verify that splhi masks interrupts: run a busy-wait calibrated against
 * timer ticks, then repeat it with interrupts off and check the tick
 * count does not move.
 */
static void
splprobe(void)
{
	u32 old, t0, elapsed, n;

	n = 1000000;
	do {
		t0 = ticks;
		spin(n);
		elapsed = ticks - t0;
		n *= 2;
	} while(elapsed < 5 && n < 128000000);

	old = splhi();
	t0 = ticks;
	spinraw(n);
	if(!arm32hwtimer())
		diag("arm32: splhi ok, polled (%d ticks per delay)\n", elapsed);
	else
		diag("arm32: splhi %s (%d ticks per delay)\n",
			ticks == t0? "ok": "FAILED", elapsed);
	splx(old);

	t0 = ticks;
	spin(n);
	diag("arm32: splx %s\n", ticks != t0? "ok": "FAILED");
}

void
arm32main(u32 dtb)
{
	u32 *vecs, *p;

	uartinit();
	arm32mark(StBoot);
	consuartputs = arm32conswrite;

	/* One Mach for the uniprocessor bring-up. */
	arm32setmach(&arm32machs[0]);
	machp()->machno = 0;
	machp()->online = 1;

#ifdef BOARD_GOYAVE
	diag("\nHARVEY-ARM32 GOYAVE (SM-T113, SC8830)\n");
#else
	diag("\nHARVEY-ARM32 VIRT\n");
#endif
	diag("arm32: cpu id %p dtb %p\n", arm32id(), dtb);
	diag("arm32: kernel %p..%p\n", (u32)KTZERO, (u32)&arm32l1);

	arm32mmuinit();
#ifdef BOARD_GOYAVE
	arm32rebootinit();
#endif
	diag("arm32: mmu on\n");

	/* The loader's DTB becomes the #P unit table (mmu on: RAM is mapped). */
	if(fdtparse((void*)dtb, 1 << 20, &fdtinfo) == 0)
		diag("arm32: fdt '%s' %ud units\n", fdtinfo.model,
			fdtinfo.ndev);
	else
		diag("arm32: no readable fdt at %p\n", dtb);

	/* Copy the vectors to 0xffff0000, clean D-cache + flush I-cache, and switch SCTLR.V. */
	vecs = (u32*)HVECTORS;
	for(p = (u32*)arm32vectors; p < (u32*)arm32vectors_end; )
		*vecs++ = *p++;
	arm32cacheclean((void*)HVECTORS, 128);
	arm32cacheflush();
	arm32sethighvectors();
	diag("arm32: vectors %p\n", (u32)HVECTORS);

	contextprobe();

	arm32gicinit();
	arm32timerinit();
	diag("arm32: timer %d Hz, probe %d, tick %d Hz\n",
		arm32timerfreq(), arm32timerprobeinterval(), Tickhz);
	arm32timerdiag();
#ifdef GOYAVE_CLOCKDIAG
	/* Clock measurement build: stop here so the four verdict lines
	 * stay on the 16-line panel. */
	for(;;)
		__asm__ volatile("wfi");
#endif

	__asm__ volatile("cpsie i" ::: "memory");
	diag("arm32: interrupts on\n");
	diag("arm32: post-cpsie\n");
	{
		char buf[64];

		snprint(buf, sizeof buf, "klibc %d %s %x", 42, "ok", 0xbeef);
		diag("arm32: snprint '%s'\n", buf);
		diag("arm32: post-snprint\n");
	}

	/* The kernel allocator (sys/src/9/arm/qmalloc.c). */
	diag("arm32: kernel libc print works\n");
	mallocinit();
	{
		void *a, *b;

		a = malloc(1000);
		b = malloc(2000);
		if(a == nil || b == nil || a == b){
			diag("arm32: kernel malloc FAILED\n");
		} else {
			memmove(a, "allocator", 10);
			diag("arm32: kernel malloc ok '%s'\n", a);
		}
		free(a);
		free(b);
	}

	/* Wait up to ~100 ms for the first hardware timer IRQ (or poll fallback). */
	{
		int w;
		for(w = 0; w < 500000 && ticks == 0; w++){
			arm32pollclock();
			if(arm32hwtimer())
				microdelay(1);
		}
		diag("arm32: timer irq %s (ticks=%d hw=%d)\n",
			ticks != 0 ? "ok" : "TIMEOUT", ticks, arm32hwtimer());
	}

	splprobe();

	/*
	 * Hand over to the shared kernel: allocator, process table, console,
	 * clock, devices and the first scheduled kernel process.
	 */
	diag("arm32: starting kernel init\n");
	arm32kernelinit();
	for(;;)
		__asm__ volatile("wfi");
}
