/*
 * This file is part of the Harvey operating system. It is subject to the
 * license terms of the GNU GPL v2 in the top-level LICENSE.gpl file.
 *
 * Syscall entry and 32-bit ARM EABI (AAPCS) argument/return marshalling.
 */
#include "u.h"
#include "../port/lib.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"
#include "../port/error.h"
#include "arm.h"
#include "ureg.h"
#include "sys.h"

/* Compose a 64-bit argument without a 32-bit shift (UBSan-clean). */
static i64
mk64(u32 hi, u32 lo)
{
	return (i64)((u64)hi * 0x100000000ULL + lo);
}

static int
isret64(u32 n)
{
	return n == R0 || n == ALARM || n == SEEK || n == NSEC;
}

static void
dispatch(u32 number, Ar0 *ar0, Ureg *u)
{
	u32 *usp;

	switch(number){
	case SEEK:
		/* i64 seek(int fd, i64 n, int type): r0=fd, r2:r3=n, sp[0]=type */
		usp = validaddr((void*)(usize)u->sp, 4, 0);
		systab[number].f(ar0, (int)u->r0,
			mk64(u->r3, u->r2), (int)usp[0]);
		break;
	case MOUNT_:
		usp = validaddr((void*)(usize)u->sp, 4, 0);
		systab[number].f(ar0, u->r0, u->r1, u->r2, u->r3, usp[0]);
		break;
	case PREAD:
	case PWRITE:
		/* i32 pread/pwrite(int fd, void *p, i32 n, i64 off): sp[0..1]=off */
		usp = validaddr((void*)(usize)u->sp, 8, 0);
		systab[number].f(ar0, (int)u->r0, (void*)(usize)u->r1,
			(i32)u->r2, mk64(usp[1], usp[0]));
		break;
	case TSEMACQUIRE:
		/* int tsemacquire(i32 *addr, u64 ms): r0=addr, r2:r3=ms */
		systab[number].f(ar0, u->r0, u->r2);
		break;
	case MOUNT:
		usp = validaddr((void*)(usize)u->sp, 8, 0);
		systab[number].f(ar0, u->r0, u->r1, u->r2, u->r3,
			usp[0], usp[1]);
		break;
	case MMAP:
		/* void *mmap(addr, len, prot, flags, int fd, i64 off): sp[0]=fd, sp[2..3]=off */
		usp = validaddr((void*)(usize)u->sp, 16, 0);
		systab[number].f(ar0, (void*)(usize)u->r0, (usize)u->r1,
			(int)u->r2, (int)u->r3, (int)usp[0],
			((i64)usp[3] << 32) | usp[2]);
		break;
	default:
		systab[number].f(ar0, u->r0, u->r1, u->r2, u->r3);
		break;
	}
}

void
arm32syscall(Ureg *u)
{
	Proc *up;
	Ar0 ar0;
	char *e;
	u32 number;

	up = externup();
	if(up == nil)
		panic("syscall without a process");
	arm32pollclock();
	number = u->r7;
	if(number == EXITS)
		diag("arm32: user process called exits(%p)\n", u->r0);
	if(number == EXEC)
		diag("syscall exec file %p argv %p\n", u->r0, u->r1);
	up->dbgreg = u;
	up->pc = u->pc;
	up->scallnr = number;
#ifdef ARM32TESTKSTACK
	if(u->pc == 0 || (u->pc >= 0x80000000 && u->pc < 0x80300000))
		print("kstack: entry pc %#x sp %#x u %#p\n", u->pc, u->sp, u);
#endif
	up->insyscall = 1;
	up->nsyscall++;
	up->nqsyscall++;
	machp()->syscall++;
	up->nerrlab = 0;
	memset(&ar0, 0, sizeof ar0);
	if(waserror()){
		diag("syscall %d error '%s'\n", (int)number, up->errstr);
		e = up->syserrstr;
		up->syserrstr = up->errstr;
		up->errstr = e;
		if(number < nsyscall)
			ar0 = systab[number].r;
		else
			ar0.vl = -1;
	}else{
		if(number >= nsyscall || systab[number].f == nil)
			error(Ebadarg);
		up->psstate = systab[number].n;
#ifdef ARM32FAULTDIAG
		arm32setentry("syscall entry", u->pc);
#endif
		spllo();
		dispatch(number, &ar0, u);
		poperror();
	}
	splhi();
	if(number == EXEC)
		diag("exec returned %p pc %p sp %p machup %p up %p\n",
			ar0.v, u->pc, u->sp, machp()->externup, up);
	if(isret64(number)){
		u->r0 = (u32)ar0.vl;
		u->r1 = (u32)((u64)ar0.vl >> 32);
	}else{
		u->r0 = ar0.p;
	}
	up->insyscall = 0;
#ifdef ARM32FAULTDIAG
	if(number != EXEC)
		arm32setentry("syscall return", u->pc);
#endif
	if(up->newtlb){
		arm32mmurelease(up);
		up->newtlb = 0;
	}
	/*
	 * exec's mmuflush() released the old table and left the kernel's
	 * TTBR0 loaded.  Install the new process table now: if this is the
	 * only runnable process the scheduler never dispatches it again.
	 */
	if(up->MMU.mmul1pa == 0)
		arm32mmuinstall(up);
	up->psstate = nil;
	up->dbgreg = nil;
	if(up->delaysched && up->state == Running)
		sched();
}
