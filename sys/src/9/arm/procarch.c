/*
 * This file is part of the Harvey operating system. It is subject to the
 * license terms of the GNU GPL v2 in the top-level LICENSE.gpl file.
 *
 * Process-side architecture: the primitive that enters a kernel process,
 * the MMU hooks (still identity-mapped: user segments do not exist yet)
 * and the idle instruction.
 */
#include "u.h"
#include "../port/lib.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"
#include "arm.h"
#include "ureg.h"

void
procsave(Proc *p)
{
	if(ARM32DIAG)
		diag("arm32: procsave pid %d text %s\n", p->pid, p->text);
	arm32stage = "procsave";
	arm32mark(StProcsave);
	arm32fpsave(&p->FPU);
}

void
procrestore(Proc *p)
{
	arm32stage = "procrestore";
	arm32mark(StProcrestore);
	arm32fprestore(&p->FPU);
}

static void
linkproc(void)
{
	Proc *up;

	up = externup();
#ifdef BOARD_GOYAVE
	diag("arm32: linkproc pid %d text %s\n", up->pid, up->text);
#endif
	arm32stage = "linkproc";
	arm32mark(StLink);
	spllo();
	arm32mark(StKpfun);
	up->kpfun(up->kparg);
	pexit("kproc dying", 0);
	for(;;)
		__asm__ volatile("wfi");
}

void
kprocchild(Proc *p, void (*func)(void *), void *arg)
{
	p->kpfun = func;
	p->kparg = arg;
	labelstart(&p->sched, linkproc, (void*)STACKALIGN((usize)(p->kstack + KSTACK)));
}

void
idlehands(void)
{
	arm32stage = "idle";
	arm32mark(StIdle);
	if(arm32hwtimer())
		__asm__ volatile("wfi");
	else
		arm32pollclock();
}

void
mmuflushtlb(void)
{
	arm32tlbflush();
}

void
mmuprocinit(Proc *p)
{
	p->MMU.mmul1pa = 0;
	p->MMU.ptpages = nil;
	memset(&p->FPU, 0, sizeof p->FPU);
}

void
mmuswitch(Proc *p)
{
	if(p->newtlb && !p->insyscall){
		arm32mmurelease(p);
		p->newtlb = 0;
	}
	/*
	 * A user process created by rfork or exec starts with no table.
	 * Installing the kernel table here would make every user fetch
	 * fault against a table the fault handler is not filling; with no
	 * peer to force another dispatch, it would never recover.
	 */
	if(p->MMU.mmul1pa == 0 && p->kp == 0)
		arm32mmuinstall(p);
	else
		arm32mmuswitch(p->MMU.mmul1pa);
}

void
mmurelease(Proc *p)
{
	arm32mmurelease(p);
}

void
mmuidle(void)
{
	arm32mmuswitch(0);
}

usize
userpc(Ureg *u)
{
	return u == nil ? 0 : u->pc;
}

usize
dbgpc(Proc *p)
{
	return p->dbgreg == nil ? 0 : ((Ureg*)p->dbgreg)->pc;
}

void
setkernur(Ureg *r, Proc *p)
{
	r->pc = 0;
	r->sp = p->sched.sp;
	r->psr = PsrMsvc | PsrDirq | PsrDfiq;
}

void
setregisters(Ureg *r, char *target, char *source, int n)
{
	u32 psr;

	psr = r->psr;
	memmove(target, source, n);
	/* /proc/regs must not be able to change the mode. */
	r->psr = (r->psr & ~0x1f) | (psr & 0x1f);
}

void
ureg2gdb(Ureg *r, usize *g)
{
	int i;

	for(i = 0; i < 16; i++)
		g[i] = ((u32*)r)[i];
	g[16] = r->psr;
}

/*
 * exec: the port pushes argc, argv and a nil terminator onto the temporary
 * stack.  Keep it 8-byte aligned and remember argc for sysexecregs.
 */
usize
sysexecstack(usize stack, int argc)
{
	Proc *p = externup();
	usize sp;

	p->execargc = argc;
	sp = stack & ~(usize)7;
	/* sysproc pushes argc + argc pointers + nil = (argc + 2) 4-byte words. */
	if(argc & 1)
		sp -= 4;
	return sp;
}

/*
 * Fill the current trap frame with the new program's entry state.  The
 * SVC return path loads exactly this frame, so returning from the exec
 * syscall lands in the new image.
 */
void *
sysexecregs(usize entry, u32 ssize, void *tos)
{
	Proc *p = externup();
	Ureg *r;
	usize sp;

	r = p->dbgreg;
	if(r == nil)
		panic("exec: no user frame");
	sp = (USTKTOP - ssize) & ~(usize)7;
	memset(r, 0, sizeof *r);
	r->sp = sp;
	r->pc = entry;
#ifdef ARM32FAULTDIAG
	arm32setentry("exec", entry);
#endif
	r->psr = PsrMusr;
	r->r0 = p->execargc;
	r->r1 = sp + sizeof(usize);
	r->r2 = (usize)tos;
#if ARM32DIAG
	diag("exec regs: entry %p ssize %ux sp %p argv %p tos %p argc %d\n",
		entry, ssize, sp, r->r1, r->r2, p->execargc);
#endif
	return (void *)(usize)p->execargc;
}
