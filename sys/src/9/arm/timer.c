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
 * On SC8830 / SCX30G, AON Timer 1 (0x40050020) is a continuous 32-bit
 * 32768 Hz hardware counter and AON Timer 0 (0x40050000) delivers GIC
 * SPI 28 (ID 60) interrupts.  Keep PMCCNTR initialized as a fallback.
 */
static u32 pmclast;
static u32 pmcperus;		/* cycles per microsecond, capped at 1 */
static u64 timerdeadline;	/* fastticks() deadline, see timerset */
static int aonhw;		/* 1 when AON 32768 Hz timer is live */
static u32 aonlast;
static u64 aonticks;
#endif

int
arm32hwtimer(void)
{
#ifdef BOARD_GOYAVE
	return aonhw;
#else
	return 1;
#endif
}

u64
arm32fastnow(void)
{
#ifdef BOARD_GOYAVE
	if(aonhw){
		Mpl pl;
		u32 now, d;
		u64 us;

		/*
		 * fastticks() is called from both the watch/process context and
		 * the timer interrupt (todfix, profclock).  The AON counter is
		 * 32768 Hz (vendor-sc/mach/timex.h:18 CLOCK_TICK_RATE, and
		 * mach/chip_x30g/__clock_tree.h:28 ext_32k 32768), so a 32-bit
		 * counter spans 2^32/32768 = 131072 s.  With the read and the
		 * update unlocked, an interrupt between them leaves the
		 * interrupted caller with aonlast newer than its `now`: the
		 * u32 difference becomes 2^32 - epsilon, and time jumps
		 * ~131072 s (the observed `todfix 131072084228000`).  Serialize
		 * with the interrupt mask; this is a uniprocessor and nothing
		 * sleeps here.
		 */
		pl = splhi();
		now = ~(*(volatile u32*)(0x40050020 + 0x10));
		d = now - aonlast;
		aonlast = now;
		aonticks += d;
		us = (aonticks * 1000000ULL) >> 15;
		splx(pl);
		return us;
	}
	if(pmcperus != 0)
		return fasttime + (arm32pmcread() - pmclast) / pmcperus;
#endif
	return fasttime;
}

#ifdef ARM32TESTTODJUMP
void
arm32testfastjump(u64 ticks)
{
#ifdef BOARD_GOYAVE
	aonticks += ticks;
#else
	fasttime += ticks;
#endif
	print("timer: forced fastticks jump %llud\n", ticks);
}
#endif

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
 * SC8830 / SCX30G physical addresses (__hardware-sc8830.h & chip_x30g):
 *   AonTmrBase  0x40050000  (SPRD_GPTIMER0_PHYS: T0 +0x00, T1 +0x20, 32768 Hz)
 *   SprdInt     0x40200000  (SPRD_INT_PHYS: AON wakeup INTC, bit 2 = timers)
 *   Syscnt      0x40230000  (SPRD_SYSCNT_PHYS: 1 kHz millisecond counter)
 *   AonClk      0x402d0000  (SPRD_AONCKG_PHYS)
 *   AonApb      0x402e0000  (SPRD_AONAPB_PHYS: EB0 +0x00, RTC_EB +0x10)
 *   ApbReg      0x71300000  (SPRD_APBREG_PHYS: APB_EB +0x00)
 *   SprdIntc0   0x71400000  (SPRD_INTC0_PHYS: bit 28 = IRQ_AONTMR0_INT)
 */
enum {
	AonTmrBase	= 0x40050000,
	AonTmr1		= 0x20,
	AonLoad		= 0x00,
	AonValue	= 0x04,
	AonCtl		= 0x08,
	AonInt		= 0x0c,
	AonCntRd	= 0x10,
	AonPeriod	= 1 << 6,
	AonEnable	= 1 << 7,
	AonNew		= 1 << 8,
	AonIntEn	= 1 << 0,
	AonIntClr	= 1 << 3,
	AonIntBusy	= 1 << 4,
	AonHz		= 32768,

	SprdInt		= 0x40200000,
	ApbReg		= 0x71300000,
	SprdIntc0	= 0x71400000,
	IntcIrqEn	= 0x08,
	BitUart1Eb	= 1 << 14,
	BitIntc0Eb	= 1 << 19,

	AonApb		= 0x402e0000,
	AonClk		= 0x402d0000,
	GlbSet		= 0x1000,
	Eb0		= 0x00,
	RtcEb		= 0x10,
	BitApSyst	= 1 << 10,
	BitAonTmr	= 1 << 11,
	BitApTmr0	= 1 << 12,
	BitAonIntc	= 1 << 15,
	BitApSystRtc	= 1 << 3,
	BitAonTmrRtc	= 1 << 4,
	BitApTmr0Rtc	= 1 << 5,

	Syscnt		= 0x40230000,
	Syscmp		= 0x00,
	Syscount	= 0x04,
	Sysctl		= 0x08,
	Sysshadow	= 0x0c,
};

#define TMR(r)	(*(volatile u32*)(AonTmrBase + (r)))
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
	u32 t1, t2;

	pmcinit();
	anaclockinit();

	/* Enable AON APB + 32 kHz RTC count clocks + INTC wakeup routing (irq.c). */
	*(volatile u32*)(AonApb + GlbSet + Eb0) =
		BitAonTmr | BitApSyst | BitApTmr0 | BitAonIntc;
	*(volatile u32*)(AonApb + GlbSet + RtcEb) =
		BitAonTmrRtc | BitApSystRtc | BitApTmr0Rtc;
	*(volatile u32*)(ApbReg + GlbSet) = BitIntc0Eb | BitUart1Eb;
	*(volatile u32*)(SprdIntc0 + IntcIrqEn) = 1u << 28;
	*(volatile u32*)(SprdInt + IntcIrqEn) = 1u << 2;

	/* Start AON Timer 1 (32768 Hz continuous 32-bit clocksource). */
	TMR(AonTmr1 + AonInt) = 0;
	TMR(AonTmr1 + AonCtl) = AonPeriod | AonNew;
	TMR(AonTmr1 + AonLoad) = 0xffffffffu;
	TMR(AonTmr1 + AonCtl) = AonPeriod | AonNew | AonEnable;

	t1 = ~TMR(AonTmr1 + AonCntRd);
	microdelay(2000);
	t2 = ~TMR(AonTmr1 + AonCntRd);

	if(t1 != t2){
		aonhw = 1;
		aonlast = t2;
		aonticks = 0;
		timerfreq = AonHz;
		probeinterval = AonHz / HZ;
		if(probeinterval < 4)
			probeinterval = 4;
		lastus = 1000000 / HZ;

		/* Arm AON Timer 0 (GIC SPI 28 = ID 60) periodic for boot probe. */
		while(TMR(AonInt) & AonIntBusy)
			;
		TMR(AonCtl) = 0;
		TMR(AonInt) = AonIntClr;
		TMR(AonLoad) = probeinterval;
		TMR(AonCtl) = AonPeriod | AonEnable;
		TMR(AonInt) = AonIntEn;
		return;
	}

	/* Fallback to polled PMCCNTR if AON Timer 1 did not advance. */
	aonhw = 0;
	timerfreq = PmcHz;
	probeinterval = PmcHz / HZ;
	lastus = 1000000 / HZ;
	timerdeadline = fasttime + lastus;
}

void
arm32pollclock(void)
{
	u32 d, now;
	u64 us;
	Proc *up;

	if(aonhw)
		return;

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

	arm32mark(StPoll);
	arm32stage = "poll timerintr";
	arm32mark(StPollIntr);
	timerintr(nil, 0);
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
	if(aonhw)
		TMR(AonInt) = TMR(AonInt) | AonIntClr;
}

void
arm32timerdiag(void)
{
	u32 p1, p2, t1, t2, y1, y2;

	p1 = arm32pmcread();
	t1 = ~TMR(AonTmr1 + AonCntRd);
	y1 = SYS(Sysshadow);
	microdelay(3000);
	p2 = arm32pmcread();
	t2 = ~TMR(AonTmr1 + AonCntRd);
	y2 = SYS(Sysshadow);
	printk("PMC %d AON %d (%ud->%ud) SYS %d (%ud->%ud) EB %ux/%ux\n",
		p1 != p2, t1 != t2, t1, t2, y1 != y2, y1, y2,
		*(volatile u32*)(AonApb + Eb0),
		*(volatile u32*)(AonApb + RtcEb));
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
	u64 hz, now, delta;
	u32 cyc;

	if(!aonhw){
		timerdeadline = when;
		return;
	}
	now = fastticks(&hz);
	delta = (when <= now) ? 1 : (when - now);
	if(delta > 10000000ULL)
		delta = 10000000ULL;
	cyc = (u32)((delta * AonHz + 999999ULL) / 1000000ULL);
	if(cyc < 4)
		cyc = 4;
	lastus = (u32)delta;
	while(TMR(AonInt) & AonIntBusy)
		;
	TMR(AonCtl) = 0;		/* ONETIME_MODE | TIMER_DISABLE */
	TMR(AonLoad) = cyc;
	TMR(AonCtl) = AonEnable;
	TMR(AonInt) = AonIntEn;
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
