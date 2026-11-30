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
#include "context.h"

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

static Label touchlabel;
static int touchguard;
static u32 gval;
static u32 touchspl;

/*
 * Guarded device access.  A data abort in arm32kernfault() longjmps back
 * here, so a wrong/gated register prints its address and probing continues
 * instead of panicking the boot process.
 */
int
arm32touchfault(u32 far)
{
	USED(far);
	if(!touchguard)
		return 0;
	touchguard = 0;
	gotolabel(&touchlabel);
	return 1;
}

static u32
rd(u32 a)
{
	touchspl = splhi();
	touchguard = 1;
	if(slim_setlabel(&touchlabel) == 0){
		gval = *(volatile u32*)a;
		touchguard = 0;
		splx(touchspl);
		return gval;
	}
	touchguard = 0;
	splx(touchspl);
	print("touch: fault at %#x (read)\n", a);
	return 0;
}

static void
wr(u32 a, u32 v)
{
	touchspl = splhi();
	touchguard = 1;
	if(slim_setlabel(&touchlabel) == 0){
		*(volatile u32*)a = v;
		touchguard = 0;
		splx(touchspl);
		return;
	}
	touchguard = 0;
	splx(touchspl);
	print("touch: fault at %#x (write)\n", a);
}

/* Poll CTL/CMD status as i2c-sprd.c:145-166. */
static int
i2cwait(u32 off, u32 bit, int set)
{
	int i;

	for(i = 0; i < 5000; i++){
		if(((rd(I2c1 + off) & bit) != 0) == set)
			return 0;
		microdelay(1);
	}
	return -1;
}

static void
i2cclrint(void)
{
	wr(I2c1 + I2cCmd, (rd(I2c1 + I2cCmd) & 0xff00) | 1);
}

static int
i2cdone(void)
{
	if(i2cwait(I2cCtl, I2cInt, 1) < 0)
		return -1;
	i2cclrint();
	if(i2cwait(I2cCmd, I2cBusy, 0) < 0)
		return -1;
	if(i2cwait(I2cCmd, I2cAck, 0) < 0)
		return -1;
	return 0;
}

static int
i2cbyte(int byte, int stop)
{
	wr(I2c1 + I2cCmd, i2c_write_cmd(byte, stop));
	return i2cdone();
}

static int
i2creadbyte(int stop, u8 *b)
{
	wr(I2c1 + I2cCmd, i2c_read_cmd(stop));
	if(i2cdone() < 0)
		return -1;
	*b = (u8)(rd(I2c1 + I2cCmd) >> 8);
	return 0;
}

static int
i2cstart(int addr, int read)
{
	wr(I2c1 + I2cCtl, rd(I2c1 + I2cCtl) | I2cEn | I2cIe);
	wr(I2c1 + I2cCmd, i2c_start_cmd(addr, read));
	return i2cdone();
}

static int
i2cwrite(int addr, u8 *b, int n, int stop)
{
	int i;

	if(i2cstart(addr, 0) < 0)
		return -1;
	for(i = 0; i < n; i++)
		if(i2cbyte(b[i], stop && i == n - 1) < 0)
			return -1;
	return 0;
}

static int
i2cread(int addr, u8 *b, int n)
{
	int i;

	if(i2cstart(addr, 1) < 0)
		return -1;
	for(i = 0; i < n; i++)
		if(i2creadbyte(i == n - 1, &b[i]) < 0)
			return -1;
	return 0;
}

/* Write R0,R1 without stop, then repeated-start read: i2c-sprd.c:243-309. */
static int
i2creg(int addr, u8 r0, u8 r1, u8 *b, int n)
{
	u8 reg[2];

	reg[0] = r0;
	reg[1] = r1;
	if(i2cwrite(addr, reg, 2, 0) < 0)
		return -1;
	return i2cread(addr, b, n);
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
static void
gpio82init(void)
{
	u32 a = GpioReg;

	print("touch: gpio clock on\n");
	wr(AonApbEb0, rd(AonApbEb0) | (1u << 3));
	microdelay(10);
	print("touch: gpio clock ok\n");
	wr(a + GpioDmsk, rd(a + GpioDmsk) | GpioBit);
	wr(a + GpioDir, rd(a + GpioDir) & ~GpioBit);
	wr(a + GpioInen, rd(a + GpioInen) | GpioBit);
	wr(a + GpioIs, rd(a + GpioIs) | GpioBit);
	wr(a + GpioIbe, rd(a + GpioIbe) & ~GpioBit);
	wr(a + GpioIev, rd(a + GpioIev) & ~GpioBit);	/* level low */
	wr(a + GpioIe, rd(a + GpioIe) | GpioBit);
	wr(a + GpioIc, GpioBit);
}

static void
printhex(u8 *b, int n)
{
	int i;

	print("touch: raw");
	for(i = 0; i < n; i++)
		print(" %02x", b[i]);
	print("\n");
}

#ifdef ARM32TESTGUARD
/*
 * QEMU-only abort-guard test.  0x90000000 is outside the virt RAM map
 * (arm32mmuinit maps only up to DRAMTOP 0x80000000), so the translation
 * fault is synchronous.  Built only with ARM32TESTGUARD=1|2.
 */
void
touchguardtest(void)
{
	u32 v;

#if ARM32TESTGUARD == 2
	print("guard: read %#x unguarded\n", 0x90000000);
	v = *(volatile u32*)0x90000000;	/* unguarded: must panic */
	print("guard: unguarded read returned %#x\n", v);
#else
	/* 0x90000000: unmapped -> translation fault (precise). */
	print("guard: read %#x\n", 0x90000000);
	v = rd(0x90000000);
	print("guard: guarded read returned %#x\n", v);
	wr(0x90000000, 0);
	print("guard: guarded write returned\n");
	/* 0x10000000: mapped Device on virt but no slave answers. */
	print("guard: read %#x (device hole)\n", 0x10000000);
	v = rd(0x10000000);
	print("guard: guarded device read returned %#x\n", v);
	wr(0x10000000, 0);
	print("guard: guarded device write returned\n");
#endif
	print("guard: done\n");
}
#endif

void
touchdiag(void)
{
	u8 b[128], info, size;
	int i, trigger, format, esize, eread, ferr, serr, acks, level, irqs;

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
		print("touch: ic id %#x\n", b[0]);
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

	gpio82init();
	print("touch: GPIO82 level-low; 10 s level/counter:\n");
	irqs = 0;
	for(i = 0; i < 10; i++){
		level = (rd(GpioReg + GpioData) & GpioBit) != 0;
		if(rd(GpioReg + GpioMis) & GpioBit)
			irqs++;
		print("touch: gpio82 data %d mis %d ris %d irqs %d\n",
			level, (rd(GpioReg + GpioMis) & GpioBit) != 0,
			(rd(GpioReg + GpioRis) & GpioBit) != 0, irqs);
		microdelay(1000000);
	}
	print("touch: gpio config done\n");
	print("touch: raw events follow\n");
	for(;;){
		if((rd(GpioReg + GpioMis) & GpioBit) == 0){
			microdelay(10000);
			continue;
		}
		irqs++;
		if(i2creg(TouchAddr, 2, 0x10, b, 1) < 0){
			wr(GpioReg + GpioIc, GpioBit);
			continue;
		}
		info = b[0];
		size = info & 0x7f;
		print("touch: info %02x size %d irqs %d\n", info, size, irqs);
		if(size + 1 > (int)sizeof b){
			print("touch: packet too large %d\n", size);
			wr(GpioReg + GpioIc, GpioBit);
			continue;
		}
		if(i2creg(TouchAddr, 2, 0x10, b, size + 1) < 0){
			wr(GpioReg + GpioIc, GpioBit);
			continue;
		}
		printhex(b, size + 1);
		{
			MipPacket p;
			if(mip_parse(b, size + 1, esize, &p) == 0){
				if(p.alert)
					print("touch: alert %d\n", p.alert);
				for(i = 0; i < p.nevent; i++)
					print("touch: event id %d key %d x %d y %d down %d\n",
						p.ev[i].id, p.ev[i].key, p.ev[i].x,
						p.ev[i].y, p.ev[i].down);
			}else
				print("touch: parser rejected packet\n");
		}
		wr(GpioReg + GpioIc, GpioBit);
		microdelay(1000);
	}
}
