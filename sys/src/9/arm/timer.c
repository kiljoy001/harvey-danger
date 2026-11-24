/*
 * This file is part of the Harvey operating system. It is subject to the
 * license terms of the GNU GPL v2 in the top-level LICENSE.gpl file.
 *
 * GICv2 and the ARM virtual timer for QEMU's 32-bit "virt" board.  The
 * timer is the port clock's hardware clock: it fires timerintr(), which
 * runs hzclock() and any expired timers, and timerset() reprograms the
 * compare value from the fastticks deadline.
 */
#include "u.h"
#include "../port/lib.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"
#include "arm.h"
#include "ureg.h"

enum {
	GicdCtlr	= 0x000,
	GicdIsenabler	= 0x100,
	GicdIpriority	= 0x400,
	GicdItargets	= 0x800,
	GiccCtlr	= 0x000,
	GiccPmr		= 0x004,
	GiccIar		= 0x00c,
	GiccEoir	= 0x010,

	Timerirq	= TIMERIRQ,
};

#define gicd(r)	(*(volatile u32*)((u32)GICD + (r)))
#define gicc(r)	(*(volatile u32*)((u32)GICC + (r)))

static u32 timerfreq;
static u32 probeinterval;
static int portclock;

/*
 * The generic counter is not readable in this guest, so the clock is
 * software: every timer interrupt adds the interval that was programmed
 * to fasttime, giving fastticks() a monotonic microsecond value.
 */
static u64 fasttime;
static u32 lastus;

u64
arm32fastnow(void)
{
	return fasttime;
}

void
arm32clocktick(void)
{
	fasttime += lastus;
}

void
arm32setportclock(int on)
{
	portclock = on;
}

int
arm32portclock(void)
{
	return portclock;
}

void
arm32gicinit(void)
{
	gicd(GicdCtlr) = 0;
	gicc(GiccCtlr) = 0;

	/* Works for a PPI (<32) and for an SPI (the goyave timer is
	 * SPI 118): the enable register is banked by 32. */
	gicd(GicdIpriority + (Timerirq & ~3)) = 0xa0a0a0a0;
	gicd(GicdItargets + (Timerirq & ~3)) = 0x01010101;

	gicc(GiccPmr) = 0xf0;
	gicc(GiccCtlr) = 1;
	gicd(GicdCtlr) = 1;

	gicd(GicdIsenabler + (Timerirq / 32) * 4) = 1u << (Timerirq % 32);
}

#ifdef BOARD_GOYAVE
/*
 * The SC8830's always-on timer (AONTMR0) is a fixed 32768 Hz clock and
 * is the one the vendor kernel uses on this SoC ("timer1 fixed 32768
 * clk").  The AP timer blocks are not clocked at boot: writing them
 * stalls the bus.  Timer 0 of the AON block: LOAD 0x00, VALUE 0x04,
 * CTL 0x08 (bit 6 period, bit 7 enable), INT 0x0c (bit 0 enable,
 * bit 3 clear).  GIC: SPI 28, ID 60.
 */
enum {
	AonTmrBase	= 0xf51f4000,
	AonLoad		= 0x00,
	AonCtl		= 0x08,
	AonInt		= 0x0c,
	AonPeriod	= 1 << 6,
	AonEnable	= 1 << 7,
	AonIntEn	= 1 << 0,
	AonIntClr	= 1 << 3,
	AonHz		= 26000000,	/* ext_26m, the source we select below */
};

#define TMR(r)	(*(volatile u32*)(AonTmrBase + (r)))

/*
 * The AON APB clock enables.  The vendor's sci_enable_timer_early()
 * sets these before touching the timers:
 *
 *   sci_glb_set(REG_AON_APB_APB_EB0,
 *               BIT_AON_TMR_EB | BIT_AP_SYST_EB | BIT_AP_TMR0_EB);
 *   sci_glb_set(REG_AON_APB_APB_EB1, BIT_AP_TMR2_EB | BIT_AP_TMR1_EB);
 *
 * REG_AON_APB_APB_EB0 is 0xf5250000+0x0000, EB1 +0x0004, and the GREG
 * set alias is +0x1000.  Without them the timer registers read and
 * write but the counters never advance - the exact symptom on the
 * tablet.
 */
enum {
	AonApb		= 0xf5250000,
	AonClk		= 0xf5242000,	/* REG_AON_CLK_BASE */
	AonApbCfg	= 0x28,		/* REG_AON_CLK_AON_APB_CFG */
	GlbSet		= 0x1000,
	Eb0		= 0x00,
	Eb1		= 0x04,
	BitAonTmr	= 1 << 11,
	BitApSyst	= 1 << 10,
	BitApTmr0	= 1 << 12,
	BitApTmr1	= 1 << 9,
	BitApTmr2	= 1 << 10,
};

/*
 * The SYSCNT system counter is the only counter on this board that runs
 * without the clock-tree setup we cannot reproduce: the bootloader and
 * the vendor kernel both time in milliseconds with it
 * (SPRD_SYSCNT_BASE = 0xf5204000; +0x00 compare, +0x04 count,
 * +0x08 control, +0x0c shadow).  pm_debug_set_wakeup_timer() programs
 * it as: compare = get_sys_cnt() + N; control = 1, and its isr writes
 * 8 to control to acknowledge.
 */
enum {
	Syscnt		= 0xf5204000,
	Syscmp		= 0x00,
	Syscount	= 0x04,
	Sysctl		= 0x08,
	Sysack		= 8,
	Sysevery	= 10,		/* ms per tick, 100 Hz */
};

#define SYS(r)	(*(volatile u32*)(Syscnt + (r)))

static void
syscnt_arm(void)
{
	SYS(Syscmp) = SYS(Syscount) + Sysevery;
	SYS(Sysctl) = 1;
}

void
arm32timerinit(void)
{
	timerfreq = 1000;		/* the counter is milliseconds */
	probeinterval = Sysevery;
	lastus = 1000000 / HZ;

	*(volatile u32*)(AonApb + GlbSet + Eb0) =
		BitAonTmr | BitApSyst | BitApTmr0;
	*(volatile u32*)(AonApb + GlbSet + Eb1) = BitApTmr1 | BitApTmr2;
	microdelay(20);
	syscnt_arm();
}

void
arm32timerprobe(void)
{
	lastus = 1000000 / HZ;
	syscnt_arm();
}

void
arm32timerack(void)
{
	SYS(Sysctl) = Sysack;		/* write-1-to-clear, per sys_cnt_isr */
	syscnt_arm();
}

/* Read the timer back so a silent (unclocked) block is visible. */
void
arm32timerdiag(void)
{
	u32 v1, v2, s1, s2;

	/* The SYSCNT (0xf5204000) is the millisecond counter the
	 * bootloader and the vendor kernel use; it should advance. */
	s1 = SYS(Syscount);
	microdelay(2000);
	s2 = SYS(Syscount);
	printk("syscnt %s %u->%u ctl %ux\n",
		s1 != s2 ? "COUNTS" : "FROZEN", s1, s2, SYS(Sysctl));

	/* The vendor's clocksource is AON timer 1 (+0x20) in TIMER_NEW
	 * (CTL bit 8) mode, read through CNT_RD (+0x10 of that timer):
	 *
	 *   ctl = DISABLE|NEW|PERIOD; load = ULONG_MAX;
	 *   ctl = NEW|PERIOD; ctl = ENABLE|NEW|PERIOD;
	 *   read ~CNT_RD
	 */
	{
		volatile u32 *t1 = (volatile u32*)(AonTmrBase + 0x20);
		t1[0x08/4] = 0x40 | 0x100;	/* disable|new|period */
		t1[0x00/4] = 0xffffffff;
		t1[0x08/4] = 0x40 | 0x100;
		t1[0x08/4] = 0x40 | 0x100 | 0x80;
	}
	microdelay(2000);
	v1 = *(volatile u32*)(AonTmrBase + 0x20 + 0x10);
	microdelay(2000);
	v2 = *(volatile u32*)(AonTmrBase + 0x20 + 0x10);
	printk("aon t1 %s cnt %ux->%ux (~%ux)\n",
		v1 != v2 ? "COUNTS" : "FROZEN", v1, v2, ~v1);

	v1 = TMR(0x10);
	microdelay(2000);
	v2 = TMR(0x10);
	printk("timer %s eb0 %ux eb1 %ux ctl %ux load %ux val %ux cnt %ux->%ux int %ux\n",
		v1 != v2 ? "COUNTS" : "FROZEN",
		*(volatile u32*)(AonApb + Eb0), *(volatile u32*)(AonApb + Eb1),
		TMR(AonCtl), TMR(AonLoad), TMR(0x04), v1, v2, TMR(AonInt));
}

u32
arm32timerfreq(void)
{
	return timerfreq;
}

u32
arm32timerprobeinterval(void)
{
	return probeinterval;
}

void
arm32timerirq(void)
{
	timerintr(nil, 0);
}

void
timerset(u64 when)
{
	u64 hz, now, delta, ms;

	now = fastticks(&hz);
	if(when <= now)
		delta = 1000;
	else
		delta = when - now;
	ms = (delta + 999) / 1000;
	if(ms == 0)
		ms = 1;
	lastus = (u32)delta;
	SYS(Syscmp) = SYS(Syscount) + (u32)ms;
	SYS(Sysctl) = 1;
}

#else /* !BOARD_GOYAVE */
void
arm32timerinit(void)
{
	timerfreq = arm32cntfrq();
	if(timerfreq == 0){
		/* The SC8830 bootloader leaves CNTFRQ at 0.  The SoC's
		 * timer clock is 26 MHz (the vendored UART nodes say so
		 * too), so program CNTFRQ ourselves and use the generic
		 * counter; the SPRD timer block is not clocked at boot. */
		timerfreq = 26000000;
		arm32setcntfrq(timerfreq);
	}
	probeinterval = timerfreq / HZ;
	lastus = 1000000 / HZ;
	arm32setcntvtval(probeinterval);
	arm32setcntvctl(1);
}

/*
 * timerset is called with a fastticks() deadline (microseconds).  Program
 * the virtual timer for the delta, and let the interrupt handler tick.
 */
void
timerset(u64 when)
{
	u64 hz, now, delta, ticks;

	now = fastticks(&hz);
	if(hz == 0 || timerfreq == 0)
		return;
	if(when <= now)
		delta = 1;
	else
		delta = when - now;
	/* microseconds -> counter ticks, rounded up */
	ticks = (delta * timerfreq + 999999) / 1000000;
	if(ticks == 0)
		ticks = 1;
	/*
	 * Remember the interval just programmed: the next interrupt adds
	 * exactly this much to the software clock.
	 */
	lastus = (u32)delta;
	arm32setcntvtval((u32)ticks);
	arm32setcntvctl(1);
}

u32
arm32timerprobeinterval(void)
{
	return probeinterval;
}

void
arm32timerirq(void)
{
	timerintr(nil, 0);
}

void
arm32timerack(void)
{
}

u32
arm32timerfreq(void)
{
	return timerfreq;
}

/* Reprogram the fixed probe interval (before the port clock takes over). */
void
arm32timerprobe(void)
{
	lastus = 1000000 / HZ;
	arm32setcntvtval(probeinterval);
}
#endif /* BOARD_GOYAVE */
