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
	AonHz		= 32768,
};

#define TMR(r)	(*(volatile u32*)(AonTmrBase + (r)))

void
arm32timerinit(void)
{
	timerfreq = AonHz;
	probeinterval = AonHz / HZ;
	lastus = 1000000 / HZ;
	TMR(AonInt) = AonIntEn | AonIntClr;
	TMR(AonLoad) = probeinterval;
	TMR(AonCtl) = AonPeriod | AonEnable;
}

void
arm32timerprobe(void)
{
	lastus = 1000000 / HZ;		/* periodic: no reprogramming */
}

/* Read the timer back so a silent (unclocked) block is visible. */
void
arm32timerdiag(void)
{
	u32 v1, v2;

	v1 = TMR(0x10);
	microdelay(2000);
	v2 = TMR(0x10);
	printk("timer ctl %ux load %ux val %ux cnt %ux->%ux int %ux pend %ux\n",
		TMR(AonCtl), TMR(AonLoad), TMR(0x04), v1, v2, TMR(AonInt),
		gicd(0x200 + (Timerirq / 32) * 4));
}

void
arm32timerack(void)
{
	TMR(AonInt) = TMR(AonInt) | AonIntClr;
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
	u64 hz, now, delta, ticks;

	now = fastticks(&hz);
	if(when <= now)
		delta = 1;
	else
		delta = when - now;
	ticks = (delta * AonHz + 999999) / 1000000;
	if(ticks == 0)
		ticks = 1;
	lastus = (u32)delta;
	TMR(AonInt) = AonIntEn | AonIntClr;
	TMR(AonLoad) = (u32)ticks;
	TMR(AonCtl) = AonEnable;	/* one-shot for the port clock */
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
