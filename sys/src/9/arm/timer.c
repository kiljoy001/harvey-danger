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

#ifdef BOARD_GOYAVE
/*
 * The cycle counter is the one clock on this board that cannot be
 * stopped by a missing clock-tree or 32 kHz enable: it counts the
 * core's own cycles.  pmclast is the counter value fasttime was last
 * updated at, so fastticks() can report the part of the interval that
 * has not been folded in yet.
 */
static u32 pmclast;
static u32 pmcperus;		/* cycles per microsecond, capped at 1 */
static u64 timerdeadline;	/* fastticks() deadline, see timerset */
#endif

u64
arm32fastnow(void)
{
#ifdef BOARD_GOYAVE
	if(pmcperus != 0)
		return fasttime + (arm32pmcread() - pmclast) / pmcperus;
#endif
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
 * set alias is +0x1000.  They stick on the tablet, yet no counter
 * advances, so the count source (not the bus) is what is missing.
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
 * The SYSCNT system counter (0xf5204000, which the stock DTB's timer
 * node lists first): +0x00 compare, +0x04 count in milliseconds,
 * +0x08 control, +0x0c shadow.  The vendor's get_sys_cnt() and its
 * wakeup timer use it.  Frozen on the tablet like the AON timers;
 * kept in the diagnostic because it is cheap evidence.
 */
enum {
	Syscnt		= 0xf5204000,
	Syscmp		= 0x00,
	Syscount	= 0x04,
	Sysctl		= 0x08,
};

#define SYS(r)	(*(volatile u32*)(Syscnt + (r)))

/*
 * The ANA/ADI block, from the vendor's chip_x35 headers (the SC8830
 * maps).  The ADI controller is at 0x40030000; the ANA slave window at
 * 0x40038000 accepts plain writes, while reads go through the
 * controller's command/data registers (write the physical address to
 * RD_CMD, poll RD_DATA bit 31, take the low 16 bits).  The ANA GLB
 * registers are at window+0x800 and the RTC counters at window+0x80;
 * the PMU APB, which holds the CGM clock gates, is at 0x402b0000.
 */
enum {
	AdiCtl		= 0x40030000,
	AdiChnlPri	= 0x08,
	AdiRdCmd	= 0x24,
	AdiRdData	= 0x28,
	AdiFifoSts	= 0x2c,
	AdiChnlEn	= 0x3c,
	AdiFifoEmpty	= 1 << 10,
	AdiReadBusy	= 1u << 31,

	AnaWin		= 0x40038000,
	AnaGlb		= AnaWin + 0x800,
	AnaRtcClkEn	= 0x008,
	AnaRtcCtrl	= 0x018,
	AnaRtcSec	= 0x080,

	PmuApb		= 0x402b0000,
	PmuCgmApEn	= 0x110,

	BitRtcArch	= 1 << 0,	/* ANA_REG_GLB_RTC_CLK_EN */
	BitRtcRtc	= 1 << 1,
	BitCgm26m	= 1 << 0,	/* REG_PMU_APB_CGM_AP_EN */
};

static u32
adi_read(u32 pa)
{
	u32 v;
	int i;

	*(volatile u32*)(AdiCtl + AdiRdCmd) = pa;
	for(i = 0; i < 2000; i++){
		v = *(volatile u32*)(AdiCtl + AdiRdData);
		if((v & AdiReadBusy) == 0)
			return v & 0xffff;
		microdelay(1);
	}
	return 0xffff;
}

static void
adi_write(u32 pa, u32 v)
{
	int i;

	*(volatile u32*)pa = v & 0xffff;
	for(i = 0; i < 1000; i++){
		if(*(volatile u32*)(AdiCtl + AdiFifoSts) & AdiFifoEmpty)
			break;
		microdelay(1);
	}
}

/*
 * The state the vendor leaves to its clock init: the AP-domain gates in
 * the PMU CGM and the RTC block's clocks in the ANA.  Read them back so
 * one boot says what the bootloader left on.
 */
static void
anaclockinit(void)
{
	u32 cgm, clken, ctl, s1, s2;

	cgm = *(volatile u32*)(PmuApb + PmuCgmApEn);
	clken = adi_read(AnaGlb + AnaRtcClkEn);
	ctl = adi_read(AnaGlb + AnaRtcCtrl);

	/* __adi_init() for ADI v1 (sc8830): priority 0, VBC channels. */
	*(volatile u32*)(AdiCtl + AdiChnlPri) = 0;
	*(volatile u32*)(AdiCtl + AdiChnlEn) |= (1 << 2) | (1 << 3);

	if((cgm & BitCgm26m) == 0){
		*(volatile u32*)(PmuApb + PmuCgmApEn) = cgm | BitCgm26m;
		microdelay(10);
	}
	if((clken & (BitRtcArch | BitRtcRtc)) != (BitRtcArch | BitRtcRtc)){
		adi_write(AnaGlb + AnaRtcClkEn, clken | BitRtcArch | BitRtcRtc);
		microdelay(10);
	}

	s1 = adi_read(AnaWin + AnaRtcSec);
	microdelay(2000);
	s2 = adi_read(AnaWin + AnaRtcSec);
	printk("CLK %d%d%d\n", (cgm & BitCgm26m) != 0,
		(clken & (BitRtcArch | BitRtcRtc)) == (BitRtcArch | BitRtcRtc),
		s1 != s2);
	USED(ctl);
}

/*
 * The cycle counter.  PmcHz is nominal: we have no clocked reference to
 * calibrate against yet, so time may run a little fast or slow.  It is
 * divisible by 1000000, so the conversion is a 32-bit divide.
 */
enum {
	PmcHz		= 1200000000,	/* Cortex-A7, SC8830 */
	PmcEnable	= 1 << 0,	/* PMCR E */
	PmcResetEv	= 1 << 1,	/* PMCR P */
	PmcResetCy	= 1 << 2,	/* PMCR C */
	PmcNoDiv	= 0,		/* PMCR D clear: count every cycle */
	PmcCntr		= 1u << 31,	/* PMCNTENSET CCNTR */
};

static void
pmcinit(void)
{
	u32 cr;

	/* Clear the reset bits as well, or every write would zero the
	 * counter and it would never accumulate. */
	cr = arm32pmcrread();
	arm32pmcctl((cr & ~(PmcResetEv | PmcResetCy | (1 << 3))) |
		PmcEnable | PmcNoDiv);
	arm32pmcntenset(PmcCntr);
	pmcperus = PmcHz / 1000000;
	if(pmcperus == 0)
		pmcperus = 1;
	pmclast = arm32pmcread();
}

void
arm32timerinit(void)
{
	timerfreq = PmcHz;
	probeinterval = PmcHz / HZ;
	lastus = 1000000 / HZ;

	pmcinit();
	timerdeadline = fasttime + lastus;
}

/*
 * Polled clock.  There is no interrupt armed on this board (every
 * hardware counter reads back but does not count), so the clock is
 * advanced where the kernel spends time: the boot spin, the scheduler's
 * idle loop, syscall entry and the spl calibration loop.  In probe mode
 * (portclock is still off) it only maintains `ticks' and fasttime at
 * HZ; afterwards it hands the elapsed time to timerintr(), which runs
 * expired timers and re-arms through timerset().  hzclock() is run once
 * per timerintr, so sys->ticks still advances at HZ.
 */
void
arm32pollclock(void)
{
	u32 d, now;
	u64 us;
	Proc *up;

	now = arm32pmcread();
	d = now - pmclast;
	if(d < pmcperus)
		return;
	pmclast = now;
	us = d / pmcperus;

	if(!portclock){
		while(us >= lastus){
			us -= lastus;
			fasttime += lastus;
			ticks++;
		}
		return;
	}

	fasttime += us;
	if(fasttime < timerdeadline)
		return;

	/*
	 * Run expired timers even while idle: idlehands() is called from
	 * inside runproc(), and this poll is the only place the sleep
	 * timers can expire, because there is no clock interrupt.
	 * timerintr never switches processes itself, so it is safe here;
	 * only the explicit sched() below must be skipped (sched is not
	 * reentrant with runproc).
	 */
	arm32mark(StPoll);
	arm32stage = "poll timerintr";
	arm32mark(StPollIntr);
	timerintr(nil, 0);
	/* timerintr re-arms through timerset() when a timer is queued;
	 * if the queue was empty, keep the HZ cadence ourselves. */
	if(timerdeadline <= fasttime)
		timerdeadline = fasttime + 1000000 / HZ;

	up = machp()->externup;
	if(!machp()->inidle && up != nil && up->delaysched &&
	   up->state == Running){
		arm32stage = "poll sched";
		arm32mark(StPollSched);
		sched();
	}
	arm32stage = "poll";
}

void
arm32timerprobe(void)
{
	lastus = 1000000 / HZ;
}

void
arm32timerack(void)
{
}

/*
 * One digit per clock, so a single line off the panel settles each
 * question: CLK <cgm26m><rtcclk><rtc-counts>, PMC (cycle counter),
 * AON (timer 0 counts), SYS (the millisecond counter).
 */
void
arm32timerdiag(void)
{
	u32 p1, p2, t1, t2, y1, y2;

	anaclockinit();

	p1 = arm32pmcread();
	microdelay(2000);
	p2 = arm32pmcread();
	printk("PMC %d\n", p1 != p2);

	/* Program AON timer 0 the vendor way, then read its counter. */
	TMR(AonInt) = AonIntClr;
	TMR(AonCtl) = AonPeriod;
	TMR(AonLoad) = 0x8000;
	TMR(AonCtl) = AonPeriod | AonEnable;
	t1 = TMR(0x10);
	microdelay(2000);
	t2 = TMR(0x10);
	printk("AON %d\n", t1 != t2);

	y1 = SYS(Syscount);
	microdelay(2000);
	y2 = SYS(Syscount);
	printk("SYS %d\n", y1 != y2);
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

/*
 * Record the deadline; arm32pollclock() compares fastticks() against it
 * and calls timerintr() when it arrives.  No MMIO: the poll interval is
 * whatever the callers give us.
 */
void
timerset(u64 when)
{
	timerdeadline = when;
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

/* The virtual timer delivers its own interrupt; nothing to poll. */
void
arm32pollclock(void)
{
}

/* Read the generic counter back: the virt board's clock is hardware. */
void
arm32timerdiag(void)
{
	u32 v1, v2;

	v1 = arm32cntvct();
	microdelay(2000);
	v2 = arm32cntvct();
	printk("cntvct %s %ux->%ux frq %ud\n",
		v1 != v2 ? "COUNTS" : "FROZEN", v1, v2, arm32cntfrq());
}
#endif /* BOARD_GOYAVE */
