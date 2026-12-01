/*
 * This file is part of the Harvey operating system. It is subject to the
 * GNU GPL v2 in the top-level LICENSE.gpl file.
 */
#ifndef HARVEY_ARM_FNS_H
#define HARVEY_ARM_FNS_H

#include "../port/portfns.h"

#define PTR2UINT(p)	((usize)(p))
#define UINT2PTR(i)	((void*)(usize)(i))
#define KADDR(pa)	((void*)(usize)(pa))
#define PADDR(p)	((usize)(p))
#define evenaddr(x)	((void)0)
#define kmapinval()	((void)0)

KMap *kmap(Page *);
Mach *getac(Proc *, int);
int aoutldseg(void *, usize *, Ldseg **, char *, u32);
usize sysexecstack(usize, int);
void sysprocsetup(Proc *);
void *sysexecregs(usize, u32, void *);
void dumpgpr(Ureg *);
int CASW(u32 *, u32, u32);
int userureg(Ureg *);
int fpudevprocio(Proc *, void *, i32, usize, int);
u64 rdtsc(void);
int backtrace_list(usize, usize, usize *, usize);
void archfmtinstall(void);
void hi(char *);
void die(char *);

#define setlabel(label)	slim_setlabel(label)
#define waserror()	setlabel(&up->errlab[up->nerrlab++])
#define poperror()	up->nerrlab--

/* The shared lock implementation expects TAS to return the old value. */
#define TAS(p)		__atomic_exchange_n((p), 1U, __ATOMIC_ACQUIRE)
static inline void
mfence(void)
{
	__asm__ volatile("dmb ish" ::: "memory");
}

/*
 * port/proc.c calls the AArch64 IPI hook by name; keep the shared source
 * untouched and let a single define map it onto this port's version.
 */
#define arm64ipi	arm32ipi

Mach *machp(void);
extern Mach arm32machs[];
void arm32setmach(Mach *);
void arm32cpuirqinit(int);
void arm32ipi(void);
void arm32gicinit(void);
void arm32timerinit(void);
void arm32timerirq(void);
void arm32timerprobe(void);
void arm32timerack(void);
void arm32timerdiag(void);
void arm32pollclock(void);
int arm32hwtimer(void);
u64 arm32cntvct(void);
u32 arm32sp(void);
u32 arm32lr(void);
u32 arm32spsr(void);
u32 arm32ifar(void);
extern char *arm32stage;
void arm32mark(int);
void arm32cacheclean(void*, u32);
void arm32trace(char);
enum {
	StBoot, StSchedinit, StProcsave, StProcrestore, StIdle,
	StPoll, StPollIntr, StPollSched,
	StLink, StKpfun, StKtest, StMmuprobe, StMmuPage, StMmuMap,
	StMmuSw, StMmuRead, StMmuBack, StDevroot, StLoop, StSleep,
	StWoke, StUserprobe, StEnteruser,
	Nmark,
};
u32 arm32pmcread(void);
u32 arm32pmcrread(void);
void arm32pmcctl(u32);
void arm32pmcntenset(u32);
extern volatile u32 ticks;
u32 arm32timerprobeinterval(void);
u32 arm32timerfreq(void);
u64 arm32fastnow(void);
void arm32clocktick(void);
int _tas(int*);
void arm32setportclock(int);
int arm32portclock(void);
void arm32kernelinit(void);
u32 arm32elfload(u8 *, usize, u32 *);
void arm32physinit(u32);
u32 arm32physfreepages(void);
void links(void);
void setmachsched(Mach *);
int arm32ipiprobe(void);
static inline Proc *
externup(void)
{
	return machp()->externup;
}

Mpl splhi(void);
Mpl spllo(void);
void splx(Mpl);
void procsave(Proc *);
void procrestore(Proc *);
void mmuflushtlb(void);
void mmuput(usize, Page *, u32);
void arm32mmuswitch(u32);
void arm32mmurelease(Proc *);
void arm32mmuinstall(Proc *);
u32 arm32ttbr0(void);
void arm32walk(char *, u32);
void mmuswitch(Proc *);
void mmurelease(Proc *);
void mmuprocinit(Proc *);
void idlehands(void);
void coherence(void);
void dcacheclean(void *, usize);
void dcachecleanall(void);
int corecolor(int);
void cycles(u64 *);
void stopac(Proc *);
void intrac(Proc *);
void DONE(void);
void runacore(void);
void hardhalt(void);
void putstr(char *);
void uartputc(int);
void uartinit(void);
int infected_with_std(void);
void disinfect_std(void);
void ureg2gdb(Ureg *, usize *);
void arm32enteruser(u32, u32);
void arm32enterureg(Ureg *);
void arm32fpsave(PFPU *);
void arm32fprestore(PFPU *);
void arm32syscall(Ureg *);
void arm32pagefault(Ureg *, int);
void arm32kernfault(u32, int);
#ifdef ARM32FAULTDIAG
void arm32setentry(char *, u32);
#endif
#ifdef ARM32TESTTODJUMP
void todtestjump(i64);
void arm32testfastjump(u64);
#endif
#if defined(ARM32TESTTOUCHIRQ) || defined(ARM32TOUCH)
int touchirqid(void);
void touchirq(void);
void touchirqtest(void);
int touchirqcount(void);
int touchpktcount(void);
#endif
#ifdef ARM32TOUCH
void touchstart(void);
#endif
int hwfault(u32);
void usbprobe(void);
#ifdef ARM32TESTPROF
void proftest(void);
#endif
int pnpqueue(char *, u8 *, int);
#ifdef ARM32USBGADGET
void usbgadgetstart(void);
#endif
#ifdef ARM32USBNUM
int usbgrxid(void);
void usbgrxirq(void);
int usbgrxsetups(void);
int usbgrxouts(void);
int usbgrxerrs(void);
#endif
void arm32rebootinit(void);
void arm32rebootdownload(void);
void arm32rebootnormal(void);
void arm32rebootcmd(int, char **);
int arm32watchdoginit(void);
void arm32watchdogtick(void);
extern int arm32rebootready;
extern int arm32rebootauto;
#ifdef ARM32TESTHANG
void arm32hangtest(void);
#endif
#ifdef ARM32TESTREBOOTDL
void arm32rebootdltest(void);
#endif
int pnpqueuecompat(char *, u8 *, int);
void pnpsetrearm(void (*)(void));
void pnpsettouchirq(int (*)(int *));
void dumpmmuwalk(void);
u32 cr3get(void);
void stacksnippet(void);
int incref(Ref *);

int decref(Ref *);

#endif
