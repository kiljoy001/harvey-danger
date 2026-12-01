/*
 * Read-only MMS-449 bring-up diagnostic for goyave.
 *
 * Nothing here writes touch firmware and nothing writes R0=0x0a/0x0c.
 * The only PMIC writes are the vddsim2 enable bit and its voltage trim,
 * and only after both probes fail.  No other regulator is touched.
 */
#include "u.h"
#include "../port/lib.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"
#include "../port/error.h"
#include "touch.h"
#include "touchhw.h"
#include "hwguard.h"
#include "touchirq.h"

/*
 * Register provenance (standing order: every access is cited).
 *
 * Bases:
 *   I2C1 0x70600000        __hardware-sc8830.h:380; hardware.md:84
 *   AP_APB_EB 0x71300000   __hardware-sc8830.h:432; __regs_ap_apb.h:29
 *   AON_APB_EB0 0x402e0000 __hardware-sc8830.h:278; __regs_aon_apb.h:29
 *   ADI 0x40030000         __hardware-sc8830.h:474
 *   ANA/GLB 0x40038800     __hardware-sc8830.h:478,545,562
 *   GPIO 0x40280000        __hardware-sc8830.h:254
 *
 * I2C1:
 *   CTL/CMD/CLKD0/CLKD1/RST 0x00/0x04/0x08/0x0c/0x10
 *                            i2c-sprd.c:42-48
 *   CTL EN/IE bits 4/3       i2c-sprd.c:54-55,294
 *   CMD START/WRITE/READ/STOP/TX_ACK/INT_ACK/ACK/BUSY
 *                            i2c-sprd.c:63-70
 *   read/write/start order   i2c-sprd.c:205-231,243-309
 *   clear interrupt          i2c-sprd.c:168-174
 *   poll busy/ack            i2c-sprd.c:155-166
 *   reset sequence           i2c-sprd.c:440-441
 *   divider 26e6/(4*f)-1     i2c-sprd.c:379-390
 *   I2C1 clock gate AP_APB_EB bit 9  __regs_ap_apb.h:50
 *
 * ADI:
 *   RD_CMD/RD_DATA/CHNL_EN 0x24/0x28/0x3c  adi.c:47-53
 *   read: write RD_CMD, poll RD_DATA[31], low 16 bits  adi.c:163-190
 *   write: direct ANA address, low 16 bits             adi.c:244-266
 *   channel enable bits 2/3                             adi.c:303-340
 *   ADI clock AON_APB_EB0 bit 16                        adi.c:351;
 *                                                       __sc8830_clock_tree.h:468
 *
 * GPIO:
 *   16 lines/group at +0x80, DATA/DMSK/DIR/IS/IBE/IEV/IE/IC/INEN
 *                                                       gpio-eic.c:32-50
 *   request DMSK=1, free 0                              gpio-eic.c:170,177
 *   input DIR=0, INEN=1                                 gpio-eic.c:183-184
 *   level-low IS=1, IBE=0, IEV=0                        gpio-eic.c:411-414
 *   IE unmask, IC ack                                   gpio-eic.c:360,368,352
 *   GPIO clock AON_APB_EB0 bit 3                        __regs_aon_apb.h:101;
 *                                                       gpio-eic.c:652
 *
 * Touch/power:
 *   vddsim2 PD 0x40038814 bit 3, V 0x4003882c bits 15:8
 *                                       sc2723-regulators.dtsi:253;
 *                                       chip_x30g/__regs_ana_sc2723_glb.h:219,244
 *   vddsim2 50 ms after enable          melfas_mms400_mod.c:128
 *
 * GAPS (not picked silently):
 *   - 10 us after clock enables and after I2C reset is not in vendor-sc;
 *     kept only as a bring-up guard, listed in the report.
 *   - __sc8830_regulator_map.h:99-101 says PD BIT(4)/V_CTRL1; the board DTS
 *     and SC2723 header say BIT(3)/V_CTRL5.  This code follows the board DTS.
 *   - 0x20 BT532 alternate address is from the RE/plan, not vendor-sc.
 *   - ADI direct write is what adi.c does; there is no separate latch spec.
 */

enum {
	I2c1		= 0x70600000,	/* __hardware-sc8830.h:380 */
	I2cCtl		= 0x00,
	I2cCmd		= 0x04,
	I2cClkd0	= 0x08,
	I2cClkd1	= 0x0c,
	I2cRst		= 0x10,

	I2cInt		= 1 << 0,
	I2cAck		= 1 << 1,
	I2cBusy		= 1 << 2,
	I2cIe		= 1 << 3,
	I2cEn		= 1 << 4,

	AonApbEb0	= 0x402e0000,	/* __hardware-sc8830.h:278 */
	ApApbEb		= 0x71300000,	/* __hardware-sc8830.h:432 */
	ApI2c1Eb	= 1 << 9,
	AdiBase		= 0x40030000,	/* __hardware-sc8830.h:474 */
	AdiChnlEn	= 0x3c,
	AdiRdCmd	= 0x24,
	AdiRdData	= 0x28,
	GpioBase	= 0x40280000,	/* __hardware-sc8830.h:254 */
	GpioGroup	= 0x80,
	GpioData	= 0x00,
	GpioDmsk	= 0x04,
	GpioDir		= 0x08,
	GpioIs		= 0x0c,
	GpioIbe		= 0x10,
	GpioIev		= 0x14,
	GpioIe		= 0x18,
	GpioRis		= 0x1c,
	GpioMis		= 0x20,
	GpioIc		= 0x24,
	GpioInen	= 0x28,
	Gpio82		= 82,
	GpioBit		= 1 << 2,	/* 82 % 16 */
	GpioReg		= GpioBase + (Gpio82 / 16) * GpioGroup,

	Vddsim2Pd	= 0x40038814,	/* DTS :253; header bit3; map conflict (gap) */
	Vddsim2V	= 0x4003882c,	/* DTS :253; header V_CTRL5 bits15:8 */
	TouchAddr	= 0x48,
	AltAddr		= 0x20,
	/* d_gpio gpio@f5220000: interrupts = <0 0x23 0> (stock.dts:1690),
	 * i.e. SPI 35 = GIC 32+35 = 67; input-plan.md:66-70. */
	Touchirq	= 32 + 0x23,
	/* melfas/melfas_mms400.fw built into the stock kernel: boot, core,
	 * custom, param (touch-firmware-findings.txt:1).  Read-only compare. */
	FwBoot		= 0x122,
	FwCore		= 0x122,
	FwCustom	= 0x117,
	FwParam		= 0x117,
};

/*
 * All register access goes through the shared abort guard (hwguard.c); the
 * tag keeps the diagnostic's "touch: fault at ..." message, and every other
 * message below is unchanged.
 */
static u32
rd(u32 a)
{
	return hwrd(a, "touch");
}

static void
wr(u32 a, u32 v)
{
	hwwr(a, v, "touch");
}

/*
 * The Sprd I2C command sequence lives in touchhw_pure.c so the host tests
 * can drive it against a fake controller; this only supplies the register
 * access and the poll delay.
 */
static unsigned
i2cbusrd(I2cBus *b, unsigned off)
{
	USED(b);
	return rd(I2c1 + off);
}

static void
i2cbuswr(I2cBus *b, unsigned off, unsigned v)
{
	USED(b);
	wr(I2c1 + off, v);
}

static void
i2cbusdelay(I2cBus *b)
{
	USED(b);
	microdelay(1);
}

static I2cBus i2cbus = {
	.rd = i2cbusrd,
	.wr = i2cbuswr,
	.delay = i2cbusdelay,
};

/*
 * Write R0,R1 without stop, then repeated-start read: i2c-sprd.c:243-309.
 * The first byte of a read is the RX data in CMD[15:8], which only becomes
 * valid after the interrupt has been acknowledged with BUSY clear.
 */
static int
i2creg(int addr, u8 r0, u8 r1, u8 *b, int n)
{
	int rc;

	rc = i2c_seq_reg_read(&i2cbus, addr, r0, r1, b, n);
	if(rc < 0)
		print("touch: i2c error %d at %#x reg %#x/%#x\n",
			rc, addr, r0, r1);
	return rc;
}

static int
i2cinit(void)
{
	u32 v;

	/* clk_adi AON_APB_EB0 bit16 (__sc8830_clock_tree.h:468);
	 * I2C1 AP_APB_EB bit9 (__regs_ap_apb.h:50); reset i2c-sprd.c:440-441;
	 * divider i2c-sprd.c:379-390; CTL EN/IE i2c-sprd.c:54-55,294. */
	print("touch: i2c clock on\n");
	wr(AonApbEb0, rd(AonApbEb0) | (1u << 16));
	wr(ApApbEb, rd(ApApbEb) | ApI2c1Eb);
	microdelay(10);
	print("touch: i2c clock ok\n");

	wr(I2c1 + I2cRst, 1);
	microdelay(10);
	wr(I2c1 + I2cRst, 0);
	wr(I2c1 + I2cClkd0, i2c_clkdiv(26000000, 400000) & 0xffff);
	wr(I2c1 + I2cClkd1, i2c_clkdiv(26000000, 400000) >> 16);
	v = rd(I2c1 + I2cCtl);
	wr(I2c1 + I2cCtl, v | I2cEn | I2cIe);
	return 0;
}

static int
adi_read(u32 reg)
{
	int i, v;

	wr(AdiBase + AdiRdCmd, reg);
	for(i = 0; i < 2000; i++){
		v = rd(AdiBase + AdiRdData);
		if((v & 0x80000000u) == 0)
			return v & 0xffff;
		microdelay(1);
	}
	return -1;
}

static void
adi_write(u32 reg, u32 val)
{
	/* ANA/ADI slave registers are written directly; see adi.c:244. */
	wr(reg, val & 0xffff);
}

/* ADI read adi.c:163-190, direct write :244-266, channel enable :303-340;
 * vddsim2 DTS :253.  The vendor sequence is mms_reboot (melfas_mms400.c:38-54):
 * power_off (regulator_disable + msleep(10), _mod.c:49,94), power_on
 * (regulator_enable + msleep(50), _mod.c:41,128), then msleep(10)
 * (melfas_mms400.c:51).  The stock probe always runs this before it reads
 * the versions (_fw_update.c:308-309), even when no firmware is written.
 */
static void
touchpowercycle(void)
{
	int pd, vol, trim;

	print("touch: adi power block\n");
	wr(AonApbEb0, rd(AonApbEb0) | (1u << 16));
	wr(AdiBase + AdiChnlEn, rd(AdiBase + AdiChnlEn) | 0xc);
	microdelay(10);

	pd = adi_read(Vddsim2Pd);
	vol = adi_read(Vddsim2V);
	print("touch: vddsim2 pd %#x vol %#x\n", pd, vol);

	/* mms_power_off: disable, 10 ms.  A failed read must not write 0:
	 * the vendor clears only the regulator's own bit (gap D10). */
	if(pd >= 0)
		adi_write(Vddsim2Pd, (u32)pd | (1u << adi_ldo_pd_bit()));
	else
		print("touch: vddsim2 pd read failed; no power-off write\n");
	microdelay(10000);

	/* mms_power_on: 3.3 V trim, enable, 50 ms. */
	trim = adi_voltage_trim(1200000, 10000, 3300000);
	if(pd >= 0)
		adi_write(Vddsim2Pd, (u32)pd & ~(1u << adi_ldo_pd_bit()));
	if(vol >= 0)
		adi_write(Vddsim2V, ((u32)vol & ~0xff00) | (trim << 8));
	microdelay(50000);
	microdelay(10000);	/* mms_reboot: msleep(10) after power_on */
	print("touch: vddsim2 off 10 ms, on 50 ms, 10 ms settle (trim %d, 3.3 V)\n",
		trim);
}

/* GPIO regs/order gpio-eic.c:32-50; DMSK=1 :170; DIR/INEN :183-184;
 * level-low :411-414; IE :360/368; IC :352; GPIO clock :652. */
/*
 * tsp_vendor pins 81 and 83: the stock driver picks the firmware image from
 * them (goyave stock kernel, scratchpad G1F findings; DT node mms_ts uses
 * tsp_vendor_1 = d_gpio 81, tsp_vendor_2 = d_gpio 83, INT = d_gpio 82).
 * A GPIO level is the DATA bit of its group of 16:
 * gpio-eic.c:40-42 REG_GPIO_DATA 0x00, gpio-eic.c:33-34 group offset 0x80.
 * The block clock is AON_APB_EB0 bit 3 (gpio-eic.c:654; __regs_aon_apb.h:101).
 */
/*
 * The vendor puts the INT pin in input mode before it powers the chip:
 * gpio_request sets DMSK=1 (gpio-eic.c:170), gpio_direction_input clears DIR
 * and sets INEN (gpio-eic.c:183-184), and the IRQ is the pin (mod.c:394-399,
 * 417).  Polling does not need the EIC interrupt, but a pin left as an
 * output can hold the chip's open-drain INT high.
 */
static void
gpio82input(void)
{
	u32 v;

	wr(AonApbEb0, rd(AonApbEb0) | (1u << 3));
	microdelay(10);
	v = rd(GpioReg + GpioDmsk);
	wr(GpioReg + GpioDmsk, v | GpioBit);
	v = rd(GpioReg + GpioDir);
	wr(GpioReg + GpioDir, v & ~GpioBit);
	v = rd(GpioReg + GpioInen);
	wr(GpioReg + GpioInen, v | GpioBit);
	print("touch: gpio82 input, level %d\n",
		(rd(GpioReg + GpioData) & GpioBit) != 0);
}

#if defined(ARM32TESTTOUCHIRQ) || defined(ARM32TOUCH)
/*
 * GPIO82 interrupt path, per the vendor and the DT:
 *   - pin 82 is on d_gpio (phandle 0x34, gpiobase 0, 256 pins;
 *     stock.dts:1681-1691), parent interrupts = <0 0x23 0> = SPI 35 =
 *     GIC 67; the touch node uses that phandle (stock.dts:1894-1902).
 *   - level-low: IS=1, IBE=0, IEV=0 (vendor-sc/gpio-eic.c:411-414).
 *   - IE unmasks (gpio-eic.c:360,368); IC acknowledges (:352);
 *     MIS/RIS are the masked/raw status (:46-48).
 * The GIC banked enable register takes the SPI (timer.c:arm32gicinit).
 */
volatile int touchirqs;
volatile int touchpkts;

#define GICD32(r)	(*(volatile u32*)((u32)GICD + (r)))

enum {
	GicdIsenabler	= 0x100,
	GicdIcpendr	= 0x280,
	GicdIspendr	= 0x200,
	GicdIpriority	= 0x400,
	GicdItargets	= 0x800,
};

int
touchirqid(void)
{
	return Touchirq;
}

int
touchirqcount(void)
{
	return touchirqs;
}

int
touchpktcount(void)
{
	return touchpkts;
}

#ifdef ARM32TOUCH
#ifndef ARM32TOUCHPOLL
static Rendez touchrend;
static int touchpending;	/* packets seen by the handler, not yet read */
#endif
static int toucheventsize = 6;
#endif

static u32
touchbankbase(int bank)
{
	switch(bank){
	case TouchBankGpio:	return GpioReg;
	case TouchBankAon:	return AonApbEb0;
	case TouchBankGicd:	return (u32)GICD;
	}
	return 0;
}

static void
touchrun(TouchIrqOp *ops, int n)
{
	u32 a;
	int i;

	for(i = 0; i < n; i++){
		a = touchbankbase(ops[i].bank) + ops[i].off;
		switch(ops[i].op){
		case TouchOpSet:
			wr(a, rd(a) | ops[i].val);
			break;
		case TouchOpClear:
			wr(a, rd(a) & ~ops[i].val);
			break;
		case TouchOpWrite:
			wr(a, ops[i].val);
			break;
		}
	}
}

void
touchirq(void)
{
	TouchIrqOp ops[4];
	int n;

	touchirqs++;
	n = touchirq_ack_seq(ops, nelem(ops));
	touchrun(ops, n);
#if defined(ARM32TOUCH) && !defined(ARM32TOUCHPOLL)
	touchpending++;
	wakeup(&touchrend);
#endif
}

static void
touchirqrearm(void)
{
	TouchIrqOp ops[4];
	int n;

	n = touchirq_rearm_seq(ops, nelem(ops));
	touchrun(ops, n);
}

static void
touchirqsetup(int selftest)
{
	TouchIrqOp ops[16];
	int n;

	n = touchirq_setup_seq(ops, nelem(ops));
	touchrun(ops, n);

	print("touch: irq is %#x ibe %#x iev %#x ie %#x\n",
		rd(GpioReg + GpioIs), rd(GpioReg + GpioIbe),
		rd(GpioReg + GpioIev), rd(GpioReg + GpioIe));
	print("touch: irq mis %#x ris %#x gic %d\n",
		rd(GpioReg + GpioMis), rd(GpioReg + GpioRis), Touchirq);

	if(selftest){
		/* Prove the GIC line even before a touch: force one SPI
		 * pending. */
		touchirqs = 0;
		GICD32(GicdIspendr + (Touchirq / 32) * 4) = 1u << (Touchirq % 32);
		microdelay(1000);
		print("touch: irq selftest %d\n", touchirqs);
		touchirqrearm();
		touchirqs = 0;
	}
}

void
touchirqtest(void)
{
	touchirqsetup(1);
}

#ifdef ARM32TOUCH
/*
 * The interrupt-driven #P touch driver.  The handler (touchirq) only
 * acknowledges the GPIO, masks the level-low line and wakes this process;
 * the I2C read runs here, where a slow bus does not extend the interrupt.
 * The raw packet is handed to #P and the line is re-armed only after the
 * vendor read to the end of the packet, so INT deassert and the next edge
 * keep the vendor's timing.  The user driver parses it (input-plan.md).
 */
#ifndef ARM32TOUCHPOLL
static int
touchready(void *arg)
{
	USED(arg);
	return touchpending != 0;
}
#endif

static void
touchservice(int rearm)
{
	u8 pkt[1 + 128];
	int size;

	if(touch_packet_read(&i2cbus, TouchAddr, toucheventsize, pkt,
	    sizeof pkt, &size) < 0){
		if(rearm)
			touchirqrearm();
		return;
	}
	pnpqueuecompat("melfas,mms_ts", pkt, size);
	if(rearm)
		touchirqrearm();
}

#ifndef ARM32TOUCHPOLL
static void
touchkproc(void *arg)
{
	USED(arg);
	for(;;){
		sleep(&touchrend, touchready, nil);
		while(touchpending > 0){
			touchpending--;
			touchservice(1);
		}
	}
}
#else
static void
touchpollkproc(void *arg)
{
	Proc *up = externup();

	USED(arg);
	for(;;){
		tsleep(&up->sleep, return0, 0, 10);
		touchservice(0);
	}
}
#endif

static int
touchirqinfo(int *id)
{
	if(id != nil)
		*id = Touchirq;
	return touchirqs;
}

void
touchstart(void)
{
	u8 b[4];
	Proc *p;
	int format, esize;

	print("touch: driver start\n");
	i2cinit();
	gpio82input();
	touchpowercycle();
	if(i2creg(TouchAddr, 1, 0, b, 1) < 0){
		print("touch: driver no ack at %#x; not starting\n", TouchAddr);
		return;
	}

	/* Event size: format at R0=2/R1=4, size at R1=6; the vendor
	 * hardcodes 6 for this image, the 8-byte layout is format 1. */
	esize = 6;
	if(i2creg(TouchAddr, 2, 0x04, b, 2) == 0){
		format = b[0] | (b[1] << 8);
		if(format == 1)
			esize = 8;
	}
	if(i2creg(TouchAddr, 2, 0x06, b, 1) == 0 && b[0] == 8)
		esize = 8;
	toucheventsize = esize;
	pnpsettouchirq(touchirqinfo);

	p = newproc();
	p->kp = 1;
	p->noswap = 1;
#ifdef ARM32TOUCHPOLL
	kprocchild(p, touchpollkproc, nil);
	ready(p);
	print("touch: driver poll 10 ms, event size %d\n", esize);
#else
	touchirqsetup(0);
	pnpsetrearm(touchirqrearm);
	kprocchild(p, touchkproc, nil);
	ready(p);
	print("touch: driver event size %d, irq %d, waiting\n",
		esize, Touchirq);
#endif
}
#endif
#endif

static void
tspvendor(void)
{
	u32 a, g81, g83, type;

	wr(AonApbEb0, rd(AonApbEb0) | (1u << 3));
	microdelay(10);
	a = GpioBase + (81 / 16) * GpioGroup;
	g81 = (rd(a + GpioData) >> (81 % 16)) & 1;
	a = GpioBase + (83 / 16) * GpioGroup;
	g83 = (rd(a + GpioData) >> (83 % 16)) & 1;
	type = g81 != 0 ? 3 : (g83 == 0 ? 0 : 3);
	if(g81 == 1 && g83 == 1)
		type = 0x11;
	print("touch: tsp gpio81 %d gpio83 %d type %#x (%s fw)\n",
		g81, g83, type, type == 3 ? "G1F" : "mms400");
}

static void
shortpkt(u8 *b, int n)
{
	int i;

	print("touch: pkt");
	for(i = 0; i < n; i++)
		print(" %02x", b[i]);
	print("\n");
}

/*
 * Thirty-second touch watch, reading the packet exactly as the vendor ISR
 * does.
 *
 * The first transfer is 1 + event_size bytes at R0=2 R1=0x10: the info byte
 * plus the first event (melfas_mms400.c:493-499; MIP_R1_EVENT_PACKET_INFO
 * and PACKET_DATA at melfas_mms400_reg.h:45-46).  If the info byte's low 7
 * bits are larger than event_size, the rest comes from a continuation read
 * with no register phase (mms_i2c_read_next, melfas_mms400.c:111-147,
 * called at :514-516).  Reading to the end of the packet deasserts INT
 * (M4HP findings: 0x5bf0 -> 0x375c), so polling needs no GPIO acknowledge.
 *
 * Trigger type 1 (the firmware default, M4HP: CTRL 0x11 init 1) is the INT
 * pin.  If the chip reports type 2, the vendor's register-ready mode, poll
 * the event-ready byte at R0=6 R1=0x01 first (M4HP; melfas_mms400_reg.h:50)
 * instead of relying on the pin.
 *
 * The window is real time from fastticks(): the AON counter on goyave, the
 * tick-maintained fasttime on virt.  A packet is polled every 50 ms, the
 * banner and a countdown are repeated every 2 s and a heartbeat is printed
 * each second, so a dead controller or bus is visible without long lines.
 * The loop is bounded in both time and polls.
 */
static int touchtrigger = 1;

static void
handlepkt(u8 *b, int size, int esize, int *pkts)
{
	int i;
	MipPacket p;

	shortpkt(b, size + 1);
	(*pkts)++;
	touchpkts++;
	if(mip_parse(b, size + 1, esize, &p) == 0){
		if(p.alert)
			print("touch: alert %d\n", p.alert);
		for(i = 0; i < p.nevent; i++)
			print("touch: ev %d %d %d %d\n", p.ev[i].id,
				p.ev[i].x, p.ev[i].y, p.ev[i].down);
	}else
		print("touch: parser rejected\n");
}

void
touchpoll(int haveTouch, int esize)
{
	static u8 fake[7] = { 0x06, 0xC1, 0x21, 0x23, 0x34, 0x0A, 0x14 };
	u64 start, hz, now, next;
	int left, lastleft, beat, polls, pkts, ready, size;
	u8 info, pkt[1 + 128];

	print("touch: TOUCH THE SCREEN NOW (30 s)\n");
	start = fastticks(&hz);
	polls = pkts = 0;
	lastleft = -1;
	beat = -1;
	for(;;){
		if(polls > 2000){
			print("touch: watch bounded out\n");
			break;
		}
		now = fastticks(&hz);
		if(now - start >= 30 * hz)
			break;
		left = 30 - (int)((now - start) / hz);
		if(left != lastleft && left % 2 == 0){
			lastleft = left;
			print("touch: TOUCH THE SCREEN NOW - %d s left\n",
				left);
		}
		if((int)((now - start) / hz) != beat){
			beat = (int)((now - start) / hz);
			if(haveTouch)
#ifdef ARM32TESTTOUCHIRQ
				print("touch: beat %d pkts %d int %d irq %d\n",
					beat, pkts,
					(rd(GpioReg + GpioData) & GpioBit) != 0,
					touchirqs);
#else
				print("touch: beat %d pkts %d int %d\n", beat,
					pkts,
					(rd(GpioReg + GpioData) & GpioBit) != 0);
#endif
			else
				print("touch: beat %d pkts %d\n", beat, pkts);
		}
		if(haveTouch){
			/* Type 2: the event-ready byte replaces the INT pin. */
			ready = 1;
			if(touchtrigger == 2)
				ready = i2creg(TouchAddr, 6, 0x01, &info, 1) == 0 &&
					info != 0;
			if(ready){
				if(touch_packet_read(&i2cbus, TouchAddr, esize,
				    pkt, sizeof pkt, &size) == 0){
					if(size > 1)
						handlepkt(pkt, size - 1, esize,
							&pkts);
				}else
					print("touch: packet read error\n");
			}
#ifdef ARM32TESTTOUCHIRQ
			touchirqrearm();
#endif
		}else if(polls % 20 == 0){
			/* Test hook: one synthetic 6-byte press a second. */
			handlepkt(fake, 6, esize, &pkts);
		}
		polls++;
		next = now + hz / 20;	/* 50 ms */
		while(fastticks(&hz) < next)
			microdelay(1000);
	}
#ifdef ARM32TESTTOUCHIRQ
	print("touch: watch done, %d packets, %d polls, irq %d\n",
		pkts, polls, touchirqs);
#else
	print("touch: watch done, %d packets, %d polls\n", pkts, polls);
#endif
}

/* Compare INFO 0x20 with the melfas/melfas_mms400.fw built into the stock
 * kernel (touch-firmware-findings.txt:1).  The stock driver does this and
 * writes nothing when the versions are equal (melfas_mms438_fw_update.c:
 * 337-364); this diagnostic never writes either way. */
static void
fwcheck(u8 *b)
{
	int i, same, chip[4], file[4] = { FwBoot, FwCore, FwCustom, FwParam };

	same = 1;
	for(i = 0; i < 4; i++){
		chip[i] = b[2*i] | (b[2*i + 1] << 8);
		if(chip[i] != file[i])
			same = 0;
	}
	print("touch: fw chip %04x %04x %04x %04x file %04x %04x %04x %04x %s\n",
		chip[0], chip[1], chip[2], chip[3],
		file[0], file[1], file[2], file[3],
		same ? "up to date (not writing)" : "differs (not writing)");
}

void
touchdiag(void)
{
	u8 b[128];
	int trigger, format, esize, eread, ferr, serr, acks, mode;

	print("touch: i2c1 %#x, probe %#x then %#x\n", I2c1, TouchAddr, AltAddr);
	i2cinit();

	/* Vendor order (_mod.c:394-399, _c:906): INT is an input and the
	 * chip is power-cycled before any init read. */
	gpio82input();
	touchpowercycle();

	print("touch: probe after power cycle\n");
	acks = 0;
	if(i2creg(TouchAddr, 1, 0, b, 1) == 0){
		acks = TouchAddr;
		print("touch: %#x ack\n", TouchAddr);
	}else if(i2creg(AltAddr, 0, 0, b, 1) == 0){
		acks = AltAddr;
		print("touch: %#x ack (BT532, different protocol)\n", AltAddr);
	}else
		print("touch: no ack at %#x or %#x after the power cycle\n",
			TouchAddr, AltAddr);
	if(acks != TouchAddr){
		print("touch: diagnostic stopped\n");
		return;
	}

	print("touch: info block\n");
	memset(b, 0, sizeof b);
	if(i2creg(TouchAddr, 1, 0, b, 16) == 0){
		b[16] = 0;
		print("touch: product '%s'\n", b);
	}
	if(i2creg(TouchAddr, 1, 0x70, b, 1) == 0)
		print("touch: ic id %#x (reg 0x70 MIP_R1_INFO_IC_ID; the vendor driver never reads it)\n", b[0]);
	if(i2creg(TouchAddr, 1, 0x20, b, 8) == 0){
		print("touch: versions %02x%02x %02x%02x %02x%02x %02x%02x\n",
			b[1], b[0], b[3], b[2], b[5], b[4], b[7], b[6]);
		fwcheck(b);
	}
	if(i2creg(TouchAddr, 1, 0x10, b, 7) == 0)
		print("touch: x %d y %d nodes %d/%d keys %d\n",
			b[0] | (b[1] << 8), b[2] | (b[3] << 8), b[4], b[5], b[6]);
	print("touch: info done\n");

	print("touch: ctrl block\n");
	if(i2creg(TouchAddr, 6, 0x00, b, 1) == 0)
		print("touch: ready status %#x\n", b[0]);
	mode = -1;
	if(i2creg(TouchAddr, 6, 0x10, b, 1) == 0)
		mode = b[0];
	if(i2creg(TouchAddr, 6, 0x11, b, 1) == 0)
		trigger = b[0];
	else
		trigger = -1;
	print("touch: ctrl mode %d trigger %d\n", mode, trigger);
	touchtrigger = trigger == 2 ? 2 : 1;
	print("touch: ctrl done\n");

	print("touch: event config block\n");
	ferr = i2creg(TouchAddr, 2, 0x04, b, 2);
	if(ferr == 0)
		format = b[0] | (b[1] << 8);
	else
		format = -1;
	serr = i2creg(TouchAddr, 2, 0x06, b, 1);
	if(serr == 0)
		eread = b[0];
	else
		eread = -1;
	esize = 6;
	if(format == 1)
		esize = 8;
	else if(format == 0)
		esize = 6;
	else if(eread == 8)
		esize = 8;
	print("touch: event format %d (err %d) size %d (err %d) chosen %d\n",
		format, ferr, eread, serr, esize);
	print("touch: event config done\n");
	tspvendor();
#ifdef ARM32TESTTOUCHIRQ
	print("touch: irq block\n");
	touchirqsetup();
	print("touch: irq block done\n");
#endif
	touchpoll(1, esize);
	print("touch: diagnostic done\n");
}
