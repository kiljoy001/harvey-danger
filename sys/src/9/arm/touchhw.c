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
 * vddsim2 DTS :253, 50 ms melfas_mms400_mod.c:128. */
static void
touchpower(void)
{
	int pd, vol, trim;

	print("touch: adi power block\n");
	wr(AonApbEb0, rd(AonApbEb0) | (1u << 16));
	wr(AdiBase + AdiChnlEn, rd(AdiBase + AdiChnlEn) | 0xc);
	microdelay(10);

	pd = adi_read(Vddsim2Pd);
	vol = adi_read(Vddsim2V);
	print("touch: vddsim2 pd %#x vol %#x\n", pd, vol);

	/* vddsim2 only: clear power-down bit 3, set 3.3 V trim. */
	adi_write(Vddsim2Pd, (pd < 0 ? 0 : pd) & ~(1u << adi_ldo_pd_bit()));
	trim = adi_voltage_trim(1200000, 10000, 3300000);
	if(vol >= 0)
		adi_write(Vddsim2V, (vol & ~0xff00) | (trim << 8));
	print("touch: vddsim2 enable, trim %d (3.3 V)\n", trim);
	microdelay(50000);
	print("touch: adi power done\n");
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
 * Thirty-second touch watch without the GPIO block.
 *
 * The event packet is read the way the vendor driver reads it: packet info
 * at R0=2 R1=0x10, then the data at R1=0x11 (melfas_mms400_reg.h:45-46
 * MIP_R1_EVENT_PACKET_INFO/PACKET_DATA; the driver reads info plus the
 * first event at 0x10 and the rest at 0x11, melfas_mms400.c:493-516).
 * The size is info & 0x7f bytes of data, six per event for format 0; the
 * read to the end deasserts INT, so no GPIO acknowledge is needed.
 *
 * The window is real time from fastticks(): the AON counter on goyave, the
 * tick-maintained fasttime on virt.  A packet is polled every 50 ms, the
 * banner and a countdown are repeated every 2 s and a heartbeat is printed
 * each second, so a dead controller or bus is visible without long lines.
 * The loop is bounded in both time and polls.
 */
static void
handlepkt(u8 *b, int size, int esize, int *pkts)
{
	int i;
	MipPacket p;

	shortpkt(b, size + 1);
	(*pkts)++;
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
	int left, lastleft, beat, polls, pkts, size;
	u8 info, data[64], pkt[65];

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
			print("touch: beat %d pkts %d\n", beat, pkts);
		}
		if(haveTouch){
			if(i2creg(TouchAddr, 2, 0x10, &info, 1) == 0){
				size = info & 0x7f;
				if(size > 0 && size <= (int)sizeof data &&
				   i2creg(TouchAddr, 2, 0x11, data, size) == 0){
					pkt[0] = info;
					memmove(pkt + 1, data, size);
					handlepkt(pkt, size, esize, &pkts);
				}
			}
		}else if(polls % 20 == 0){
			/* Test hook: one synthetic 6-byte press a second. */
			handlepkt(fake, 6, esize, &pkts);
		}
		polls++;
		next = now + hz / 20;	/* 50 ms */
		while(fastticks(&hz) < next)
			microdelay(1000);
	}
	print("touch: watch done, %d packets, %d polls\n", pkts, polls);
}

void
touchdiag(void)
{
	u8 b[128];
	int trigger, format, esize, eread, ferr, serr, acks;

	print("touch: i2c1 %#x, probe %#x then %#x\n", I2c1, TouchAddr, AltAddr);
	i2cinit();
	acks = 0;
	if(i2creg(TouchAddr, 1, 0, b, 1) == 0){
		acks = TouchAddr;
		print("touch: %#x ack\n", TouchAddr);
	}else if(i2creg(AltAddr, 0, 0, b, 1) == 0){
		acks = AltAddr;
		print("touch: %#x ack (BT532, different protocol)\n", AltAddr);
	}else{
		print("touch: no ack at %#x or %#x\n", TouchAddr, AltAddr);
		touchpower();
		if(i2creg(TouchAddr, 1, 0, b, 1) == 0){
			acks = TouchAddr;
			print("touch: %#x ack after vddsim2\n", TouchAddr);
		}
	}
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
	if(i2creg(TouchAddr, 1, 0x20, b, 8) == 0)
		print("touch: versions %02x%02x %02x%02x %02x%02x %02x%02x\n",
			b[1], b[0], b[3], b[2], b[5], b[4], b[7], b[6]);
	if(i2creg(TouchAddr, 1, 0x10, b, 7) == 0)
		print("touch: x %d y %d nodes %d/%d keys %d\n",
			b[0] | (b[1] << 8), b[2] | (b[3] << 8), b[4], b[5], b[6]);
	if(i2creg(TouchAddr, 6, 0x00, b, 1) == 0)
		print("touch: ready status %#x\n", b[0]);
	print("touch: info done\n");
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
	if(i2creg(TouchAddr, 6, 0x11, b, 1) == 0)
		trigger = b[0];
	else
		trigger = -1;
	print("touch: event format %d (err %d) size %d (err %d) chosen %d trigger %d\n",
		format, ferr, eread, serr, esize, trigger);
	print("touch: event config done\n");
	tspvendor();
	touchpoll(1, esize);
	print("touch: diagnostic done\n");
}
