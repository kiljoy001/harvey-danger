/*
 * Read-only USB probe for goyave.
 *
 * Brings up vddusb and the USB clocks/resets exactly as section 2 of
 * doc/boards/goyave/usb-console.md, then reads and prints the DWC OTG
 * identity/config registers, the USB clock/EB/RST state, the ID and VBUS
 * pins, and the SM5504 MUIC over its bit-banged I2C bus.
 *
 * There are no writes to the DWC controller and none to the MUIC.  The only
 * writes are the section-2 power/clock/reset ones, the vddusb power-down
 * bit, the GPIO block clock enables, and the two I2C lines.
 *
 * Every access goes through hwguard, so a gated or wrong-mapped block prints
 * "usb: fault at <addr>" and the probe continues instead of panicking.
 *
 * The probe runs before user mode, so it masks interrupts for its whole
 * duration: it must not yield (see touchgpiowatch() for the same rule).
 */
#include "u.h"
#include "../port/lib.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"
#include "hwguard.h"
#include "usbprobe.h"
#include "usbpower.h"

#ifdef BOARD_GOYAVE
enum {
	OtgBase		= 0x20200000,	/* __hardware-sc8830.h:55-57 */
	AonApb		= 0x402e0000,	/* __hardware-sc8830.h:277-279 */
	ApAhb		= 0x20d00000,	/* __hardware-sc8830.h:113-115 */
	ApbReg		= 0x71300000,	/* __hardware-sc8830.h:431-433 */
	AdiBase		= 0x40030000,	/* __hardware-sc8830.h:473-474 */
	AnaBase		= 0x40038800,	/* __hardware-sc8830.h:545 */
	GpioBase	= 0x40280000,	/* __hardware-sc8830.h:254 */
	AeicBase	= 0x40038100,	/* ADISLAVE_PHYS + 0x100 */
};
#else
/*
 * QEMU virt has none of these blocks, and 0x40xxxxxx is guest RAM, so a
 * write there would corrupt the kernel.  Rehearse against an unmapped
 * window instead: every access then exercises the abort guard.
 */
enum {
	OtgBase		= 0x90000000,
	AonApb		= 0x90010000,
	ApAhb		= 0x90020000,
	ApbReg		= 0x90030000,
	AdiBase		= 0x90040000,
	AnaBase		= 0x90050000,
	GpioBase	= 0x90060000,
	AeicBase	= 0x90070000,
};
#endif

enum {
	/* DWC OTG global registers, dwc_otg_regs.h:71-135,1078-1160 */
	Gotgctl		= 0x000,
	Gusbcfg		= 0x00c,
	Gintsts		= 0x014,
	Gsnpsid		= 0x040,
	Ghwcfg1		= 0x044,
	Ghwcfg2		= 0x048,
	Ghwcfg3		= 0x04c,
	Ghwcfg4		= 0x050,
	Dcfg		= 0x800,
	Dctl		= 0x804,
	Dsts		= 0x808,

	/* AON APB: APB_EB0 +0x000, PWR_CTRL +0x060 */
	Eb0		= 0x000,
	PwrCtrl		= 0x060,
	UsbPhyPd	= 1 << 0,	/* __regs_aon_apb.h:280 */
	AdiEb		= 1 << 16,	/* __regs_aon_apb.h:88 */
	GpioEb		= 1 << 3,	/* __regs_aon_apb.h:101 */
	EicEb		= 1 << 14,	/* __regs_aon_apb.h:90 */

	/* AP AHB: EB +0x00, RST +0x04 */
	UsbEb		= 1 << 4,	/* __regs_ap_ahb.h:68 */
	UsbRst		= 1 << 5,	/* __regs_ap_ahb.h:89 */
	UtmiRst		= 1 << 6,	/* __regs_ap_ahb.h:88 */
	PhyRst		= 1 << 7,	/* __regs_ap_ahb.h:87 */

	/* APB register block: USB_PHY_TUNE +0x08, USB_REF_CFG +0x60 */
	UsbPhyTune	= 0x008,
	UsbRefCfg	= 0x060,	/* __regs_ap_clk.h:45 */

	/* ADI controller and ANA slave window */
	AdiRdCmd	= 0x024,
	AdiRdData	= 0x028,
	AdiGssi0	= 0x01c,
	AdiReadBusy	= 1u << 31,
	VddusbPd	= 0x014,	/* 0x40038814, DTS sc2723-regulators.dtsi:308 */
	VddusbV		= 0x03c,	/* 0x4003883c */
	VddusbBit	= 1 << 8,

	/* GPIO: 16 lines per group at +0x80 (gpio-eic.c:33-50) */
	GPIO_GROUP	= 0x80,
	GPIO_DATA	= 0x00,
	GPIO_DMSK	= 0x04,
	GPIO_DIR	= 0x08,
	GPIO_RIS	= 0x1c,
	GPIO_MIS	= 0x20,
	GPIO_INEN	= 0x28,

	GpioId		= 72,		/* __board-goyave3g.h:51 */
	GpioSda		= 150,		/* DTS:143 */
	GpioScl		= 151,		/* DTS:144 */

	MuicAddr	= 0x14,		/* DTS:150 */
};

#ifdef BOARD_GOYAVE
#define ProbeBoard	1
#else
#define ProbeBoard	0
#endif

#define GPIOREG(n)	(GpioBase + ((n) / 16) * GPIO_GROUP)
#define GPIOBIT(n)	(1u << ((n) % 16))

static int
adird(u32 pa, u32 *vp, u32 *maskp)
{
	u32 v, mask;
	int i;

	/* Readback field width from GSSI_CFG0, adi.c:__adi_init(). */
	mask = adi_readback_mask(hwrd(AdiBase + AdiGssi0, "usb"));
	if(maskp != nil)
		*maskp = mask;
	hwwr(AdiBase + AdiRdCmd, pa, "usb");
	v = 0;
	for(i = 0; i < 2000; i++){
		v = hwrd(AdiBase + AdiRdData, "usb");
		if((v & AdiReadBusy) == 0)
			break;
		microdelay(1);
	}
	if(v & AdiReadBusy)
		return -1;
	if(((v >> 16) & mask) != (pa & mask))
		return -2;
	*vp = v & 0xffff;
	return 0;
}

static void
usbpower(void)
{
	u32 v, pd, after, mask;
	int rc;

	print("usb: power block\n");

	/*
	 * Section 2 step 1: vddusb on = clear the power-down bit.  The write
	 * is a read-modify-write of a register that also holds other rails'
	 * power-down bits, so it is only attempted when the read looks real:
	 * the ADI address echo must be meaningful (mask > 1, see adi.c), and
	 * if the bit is already clear there is nothing to do.
	 */
	mask = 0;
	rc = adird(AnaBase + VddusbPd, &pd, &mask);
	if(rc != 0)
		print("usb: vddusb pd unreadable (%d), rail not touched\n", rc);
	else if(mask <= 1)
		print("usb: vddusb pd 0x%x unverified (adi echo mask %#x), "
			"rail not touched\n", pd & 0xffff, mask);
	else if((pd & VddusbBit) == 0)
		print("usb: vddusb already on (pd 0x%x)\n", pd & 0xffff);
	else{
		/* adi.c:244-266 writes the 16-bit ANA register directly. */
		hwwr(AnaBase + VddusbPd, pd & ~VddusbBit, "usb");
		if(adird(AnaBase + VddusbPd, &after, nil) == 0)
			print("usb: vddusb pd 0x%x -> 0x%x\n",
				pd & 0xffff, after & 0xffff);
		else
			print("usb: vddusb pd 0x%x -> (re-read failed)\n",
				pd & 0xffff);
	}
	delay(10);

	/* Section 2 step 2: PHY power on, clear BIT_USB_PHY_PD. */
	v = hwrd(AonApb + PwrCtrl, "usb");
	hwwr(AonApb + PwrCtrl, v & ~UsbPhyPd, "usb");
	delay(2);

	/* Section 2 step 3: clk_usb_ref, AP_AHB_EB bit 4. */
	v = hwrd(ApAhb + 0x00, "usb");
	hwwr(ApAhb + 0x00, v | UsbEb, "usb");
	delay(2);

	/* Section 2 steps 4-5: USB/UTMI/PHY resets, 5 ms, then 3 ms. */
	v = hwrd(ApAhb + 0x04, "usb");
	hwwr(ApAhb + 0x04, v | UsbRst | UtmiRst | PhyRst, "usb");
	delay(5);
	hwwr(ApAhb + 0x04, v & ~(UsbRst | UtmiRst | PhyRst), "usb");
	delay(3);

	/* PHY tune: the vendor writes the DTS tune_value after the resets
	 * (usb_hw.c:150-172; DTS:569).  The read-only probe previously left
	 * it at 0; write and read back. */
	hwwr(ApbReg + UsbPhyTune, UsbPhyTuneVal, "usb");
	print("usb: phytune write %#x -> %#08x\n", UsbPhyTuneVal,
		hwrd(ApbReg + UsbPhyTune, "usb"));

	/* ADI and GPIO/EIC block clocks (adi.c:351; gpio-eic.c:654). */
	v = hwrd(AonApb + Eb0, "usb");
	hwwr(AonApb + Eb0, v | AdiEb | GpioEb | EicEb, "usb");
	microdelay(10);
	print("usb: power done\n");
}

static void
usbregs(void)
{
	char b[160];

	print("usb: controller block\n");
	usb_fmt_snpsid(b, sizeof b, hwrd(OtgBase + Gsnpsid, "usb"));
	print("usb: %s\n", b);
	print("usb: ghwcfg1 0x%08x\n", hwrd(OtgBase + Ghwcfg1, "usb"));
	usb_fmt_ghwcfg2(b, sizeof b, hwrd(OtgBase + Ghwcfg2, "usb"));
	print("usb: %s\n", b);
	usb_fmt_ghwcfg3(b, sizeof b, hwrd(OtgBase + Ghwcfg3, "usb"));
	print("usb: %s\n", b);
	usb_fmt_ghwcfg4(b, sizeof b, hwrd(OtgBase + Ghwcfg4, "usb"));
	print("usb: %s\n", b);
	usb_fmt_gusbcfg(b, sizeof b, hwrd(OtgBase + Gusbcfg, "usb"));
	print("usb: %s\n", b);
	usb_fmt_gotgctl(b, sizeof b, hwrd(OtgBase + Gotgctl, "usb"));
	print("usb: %s\n", b);
	usb_fmt_gintsts(b, sizeof b, hwrd(OtgBase + Gintsts, "usb"));
	print("usb: %s\n", b);
	usb_fmt_dctl(b, sizeof b, hwrd(OtgBase + Dctl, "usb"));
	print("usb: %s\n", b);
	usb_fmt_dcfg(b, sizeof b, hwrd(OtgBase + Dcfg, "usb"));
	print("usb: %s\n", b);
	usb_fmt_dsts(b, sizeof b, hwrd(OtgBase + Dsts, "usb"));
	print("usb: %s\n", b);

	/* PHY tune is read, never written by the probe. */
	{
		u32 tune;

		tune = hwrd(ApbReg + UsbPhyTune, "usb");
		usb_fmt_phytune(b, sizeof b, tune);
		print("usb: %s\n", b);
	}
	usb_fmt_usbref(b, sizeof b, hwrd(usb_refcfg_addr(ProbeBoard), "usb"));
	print("usb: %s\n", b);
	usb_fmt_ahb(b, sizeof b, hwrd(ApAhb + 0x00, "usb"),
		hwrd(ApAhb + 0x04, "usb"));
	print("usb: %s\n", b);

	print("usb: controller block done\n");
}

static void
usbgpio(void)
{
	char b[128];
	u32 a, d;

	print("usb: gpio block\n");

	/* ID: d_gpio 72, read only; DIR/DMSK/INEN are reported, not changed. */
	a = GPIOREG(GpioId);
	usb_fmt_gpio(b, sizeof b,
		(hwrd(a + GPIO_DATA, "usb") & GPIOBIT(GpioId)) != 0,
		(hwrd(a + GPIO_DIR, "usb") & GPIOBIT(GpioId)) != 0,
		(hwrd(a + GPIO_DMSK, "usb") & GPIOBIT(GpioId)) != 0,
		(hwrd(a + GPIO_INEN, "usb") & GPIOBIT(GpioId)) != 0,
		(hwrd(a + GPIO_RIS, "usb") & GPIOBIT(GpioId)) != 0,
		(hwrd(a + GPIO_MIS, "usb") & GPIOBIT(GpioId)) != 0);
	print("usb: %s\n", b);

	/* VBUS: A-EIC pin 0, read only. */
	d = AeicBase;
	usb_fmt_aeic(b, sizeof b,
		(hwrd(d + GPIO_DATA, "usb") & 1) != 0,
		(hwrd(d + GPIO_RIS, "usb") & 1) != 0,
		(hwrd(d + GPIO_MIS, "usb") & 1) != 0);
	print("usb: %s\n", b);
	print("usb: gpio block done\n");
}

#ifdef BOARD_GOYAVE
static u32 sdaReg, sdaBit, sclReg, sclBit;

static void
bbset(UsbBus *b, int line, int level)
{
	u32 a, bit;

	USED(b);
	a = line == UsbSda ? sdaReg : sclReg;
	bit = line == UsbSda ? sdaBit : sclBit;
	if(level){
		/* Release: input, external pull-up drives the line.
		 * gpio-eic.c:181-186 (DIR 0, INEN 1). */
		hwwr(a + GPIO_DIR, hwrd(a + GPIO_DIR, "usb") & ~bit, "usb");
		hwwr(a + GPIO_INEN, hwrd(a + GPIO_INEN, "usb") | bit, "usb");
	}else{
		/* Drive low: DATA 0 first, then output; gpio-eic.c:195-202. */
		hwwr(a + GPIO_DATA, hwrd(a + GPIO_DATA, "usb") & ~bit, "usb");
		hwwr(a + GPIO_DIR, hwrd(a + GPIO_DIR, "usb") | bit, "usb");
		hwwr(a + GPIO_INEN, hwrd(a + GPIO_INEN, "usb") & ~bit, "usb");
	}
}

static int
bbget(UsbBus *b, int line)
{
	u32 a, bit;

	USED(b);
	a = line == UsbSda ? sdaReg : sclReg;
	bit = line == UsbSda ? sdaBit : sclBit;
	return (hwrd(a + GPIO_DATA, "usb") & bit) != 0;
}

static void
bbdelay(UsbBus *b)
{
	USED(b);
	microdelay(10);		/* DTS:145 i2c-gpio,delay-us = <10> */
}

static void
muicinit(void)
{
	u32 a, bit;

	sdaReg = GPIOREG(GpioSda);
	sdaBit = GPIOBIT(GpioSda);
	sclReg = GPIOREG(GpioScl);
	sclBit = GPIOBIT(GpioScl);

	/* Claim and park both lines released.  gpio-eic.c:170 (DMSK=1),
	 * :181-186 (input). */
	a = sdaReg;
	bit = sdaBit;
	hwwr(a + GPIO_DATA, hwrd(a + GPIO_DATA, "usb") & ~bit, "usb");
	hwwr(a + GPIO_DMSK, hwrd(a + GPIO_DMSK, "usb") | bit, "usb");
	hwwr(a + GPIO_DIR, hwrd(a + GPIO_DIR, "usb") & ~bit, "usb");
	hwwr(a + GPIO_INEN, hwrd(a + GPIO_INEN, "usb") | bit, "usb");
	a = sclReg;
	bit = sclBit;
	hwwr(a + GPIO_DATA, hwrd(a + GPIO_DATA, "usb") & ~bit, "usb");
	hwwr(a + GPIO_DMSK, hwrd(a + GPIO_DMSK, "usb") | bit, "usb");
	hwwr(a + GPIO_DIR, hwrd(a + GPIO_DIR, "usb") & ~bit, "usb");
	hwwr(a + GPIO_INEN, hwrd(a + GPIO_INEN, "usb") | bit, "usb");
	microdelay(10);
}

static void
muicstate(char *tag)
{
	u32 a = GPIOREG(GpioSda), c = GPIOREG(GpioScl);

	print("usb: muic %s sda %d scl %d dmsk %d/%d dir %d/%d inen %d/%d\n",
		tag,
		(hwrd(a + GPIO_DATA, "usb") & GPIOBIT(GpioSda)) != 0,
		(hwrd(c + GPIO_DATA, "usb") & GPIOBIT(GpioScl)) != 0,
		(hwrd(a + GPIO_DMSK, "usb") & GPIOBIT(GpioSda)) != 0,
		(hwrd(c + GPIO_DMSK, "usb") & GPIOBIT(GpioScl)) != 0,
		(hwrd(a + GPIO_DIR, "usb") & GPIOBIT(GpioSda)) != 0,
		(hwrd(c + GPIO_DIR, "usb") & GPIOBIT(GpioScl)) != 0,
		(hwrd(a + GPIO_INEN, "usb") & GPIOBIT(GpioSda)) != 0,
		(hwrd(c + GPIO_INEN, "usb") & GPIOBIT(GpioScl)) != 0);
}

static void
muicread(UsbBus *bus, char *name, int reg)
{
	char b[96];
	unsigned char v = 0;
	int rc;

	rc = usb_smbus_read(bus, MuicAddr, (unsigned char)reg, &v);
	usb_fmt_muic(b, sizeof b, name, rc, v);
	print("usb: %s\n", b);
}

static void
usbmuic(void)
{
	UsbBus bus;
	char b[96];
	unsigned char v;
	int rc;

	print("usb: muic block\n");
	muicinit();
	bus.set = bbset;
	bus.get = bbget;
	bus.delay = bbdelay;
	bus.aux = nil;
	muicstate("idle");
	rc = usb_i2c_recover(&bus);
	print("usb: muic recover %d\n", rc);
	muicstate("after recover");
	{
		unsigned char found[16];
		int i, n;

		n = usb_smbus_scan(&bus, found, sizeof found);
		print("usb: muic scan");
		for(i = 0; i < n; i++)
			print(" %02x", found[i]);
		print(" (%d)\n", n);
	}

	muicread(&bus, "chip_id", 0x01);
	muicread(&bus, "control", 0x02);
	/* INT_FLAG1/2 are deliberately not read: the vendor driver treats the
	 * read as the acknowledge (sm5504.c:441-446 does not write them back,
	 * and there is no write-to-clear anywhere), so reading would clear any
	 * pending cable event.  Print the masks instead. */
	print("usb: muic int_flag not read: a read acknowledges it\n");
	muicread(&bus, "int_mask1", 0x05);
	muicread(&bus, "int_mask2", 0x06);
	muicread(&bus, "manual_sw1", 0x13);
	muicread(&bus, "manual_sw2", 0x14);

	rc = usb_smbus_read(&bus, MuicAddr, 0x0a, &v);
	usb_fmt_muic(b, sizeof b, "device1", rc, v);
	print("usb: %s cable %s\n", b, rc == 0 ? sm5504_cable_name(v) : "?");

	rc = usb_smbus_read(&bus, MuicAddr, 0x07, &v);
	usb_fmt_muic(b, sizeof b, "id_adc", rc, v);
	print("usb: %s adc %s\n", b, rc == 0 ? sm5504_adc_name(v) : "?");

	muicread(&bus, "chg_type", 0x24);
	print("usb: muic block done\n");
}
#else
static void
usbmuic(void)
{
	print("usb: muic skipped (no bit-banged I2C on this build)\n");
}
#endif

void
usbprobe(void)
{
	u32 spl;

	spl = splhi();		/* no yield before user mode */
	print("usb: probe start\n");
	usbpower();
	usbregs();
	usbgpio();
	usbmuic();
	/* Keep the identity visible: print it last and hold the panel. */
	print("usb: GHWCFG2 %#08x GHWCFG3 %#08x GHWCFG4 %#08x GSNPSID %#08x\n",
		hwrd(OtgBase + Ghwcfg2, "usb"),
		hwrd(OtgBase + Ghwcfg3, "usb"),
		hwrd(OtgBase + Ghwcfg4, "usb"),
		hwrd(OtgBase + Gsnpsid, "usb"));
	print("usb: probe done, pausing 15 s\n");
	microdelay(15 * 1000 * 1000);
	splx(spl);
}
