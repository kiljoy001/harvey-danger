/*
 * Host tests for the read-only USB probe: the bit-banged I2C transport and
 * the register decoders.  Run with:
 *
 *	cc -Wall -Wextra -I sys/src/9/arm -o /tmp/t \
 *		util/arm/test_usbprobe.c sys/src/9/arm/usbprobe_pure.c && /tmp/t
 *
 * The I2C model below follows the bus states the pure code produces: START
 * on SDA falling while SCL is high, STOP on SDA rising while SCL is high,
 * data sampled on SCL rising, ack driven by the slave on the ninth clock.
 */
#include <stdio.h>
#include <string.h>
#include "usbprobe.h"

static int fails;

static void
eq(char *what, int got, int want)
{
	if(got != want){
		printf("FAIL %-22s got %d want %d\n", what, got, want);
		fails++;
	}
}

static void
seq(char *what, char *got, char *want)
{
	if(strcmp(got, want) != 0){
		printf("FAIL %-22s\n  got  '%s'\n  want '%s'\n", what, got, want);
		fails++;
	}
}

/* ---- fake I2C slave ---------------------------------------------------- */

enum {
	SAddrW,
	SReg,
	SAddrR,
	SData,
};

typedef struct Slave Slave;
struct Slave {
	int sda, scl, active, bit, inack, expect, nack, ackaddr;
	unsigned sh;
	unsigned char reg, data;
	unsigned char seen[8];
	int nseen;
};

static unsigned
bitof(unsigned char v, int i)
{
	return (v >> (7 - i)) & 1;
}

static void
slave_set(UsbBus *b, int line, int level)
{
	Slave *s = b->aux;

	if(line == UsbSda){
		if(level && !s->sda && s->scl && s->active){
			s->active = 0;			/* STOP */
		}else if(!level && s->sda && s->scl){
			/* START, including a repeated START mid-transaction */
			s->active = 1;
			s->bit = 0;
			s->sh = 0;
			s->inack = 0;
		}
		s->sda = level;
		return;
	}
	if(!level && s->scl && s->active && s->inack){
		/* falling edge after the ack clock: commit the byte */
		s->inack = 0;
		if(s->expect != SData && s->nseen < (int)sizeof s->seen)
			s->seen[s->nseen++] = s->sh;
		if(s->expect == SAddrW)
			s->expect = (s->sh & 1) ? SData : SReg;
		else if(s->expect == SReg)
			s->expect = SAddrW;		/* repeated start follows */
		else if(s->expect == SData)
			s->expect = SAddrW;
		s->bit = 0;
		s->sh = 0;
	}
	if(level && !s->scl && s->active){
		if(s->bit < 8){
			s->sh = (s->sh << 1) | (s->sda & 1);
			s->bit++;
		}else
			s->inack = 1;
	}
	s->scl = level;
}

static int
slave_get(UsbBus *b, int line)
{
	Slave *s = b->aux;

	if(line != UsbSda)
		return 1;
	if(s->inack || s->bit == 8){
		if(s->ackaddr != 0 && (int)(s->sh >> 1) != s->ackaddr)
			return 1;
		return s->nack ? 1 : 0;		/* ack clock */
	}
	if(s->expect == SData && s->bit > 0)
		return bitof(s->data, s->bit - 1);
	return 1;
}

static void
slave_delay(UsbBus *b)
{
	(void)b;
}

typedef struct Rec Rec;
struct Rec {
	int sda, scl, rising;
};

static void
rec_set(UsbBus *b, int line, int level)
{
	Rec *r = b->aux;

	if(line == UsbScl){
		if(level && !r->scl && ++r->rising >= 3)
			r->sda = 1;
		r->scl = level;
	}else
		r->sda = level;
}

static int
rec_get(UsbBus *b, int line)
{
	Rec *r = b->aux;

	return line == UsbSda ? r->sda : r->scl;
}

static void
rec_delay(UsbBus *b)
{
	(void)b;
}

/* ---- tests ------------------------------------------------------------- */

int
main(void)
{
	char buf[128];

	/* ADI readback mask: adi.c:340-350 formula. */
	eq("adi mask gssi=0", (int)adi_readback_mask(0), 1);
	/* (5 & 0x3f) - 0 - 1 = 4 -> (1<<6)-1 = 63 */
	eq("adi mask gssi=5", (int)adi_readback_mask(5), 63);

	/* Decoders.  Field positions are from dwc_otg_regs.h. */
	usb_fmt_snpsid(buf, sizeof buf, 0x4f542900);
	seq("snpsid ok", buf, "snpsid 0x4f542900 ok");
	usb_fmt_snpsid(buf, sizeof buf, 0x12345678);
	seq("snpsid bad", buf, "snpsid 0x12345678 bad");

	/* opmode 2, arch 2 (int dma), hsphy 1 (utmi), fsphy 2, devep 4,
	 * dynfifo 1 */
	usb_fmt_ghwcfg2(buf, sizeof buf, 0x00081252);
	seq("ghwcfg2", buf,
	    "ghwcfg2 0x00081252 opmode 2 arch 2(intdma) hsphy 1(utmi) "
	    "fsphy 2 devep 4 dynfifo 1");

	usb_fmt_ghwcfg3(buf, sizeof buf, 0x04000000);
	seq("ghwcfg3", buf, "ghwcfg3 0x04000000 dfifo 1024 lpm 0 bc 0 i2c 0");

	usb_fmt_ghwcfg4(buf, sizeof buf, 0x14004002);
	seq("ghwcfg4", buf,
	    "ghwcfg4 0x14004002 ineps 5 ctrleps 0 perioin 2 dedfifo 0 "
	    "utmi16 1 descdma 0");

	usb_fmt_gusbcfg(buf, sizeof buf, 0x00000308);
	seq("gusbcfg", buf,
	    "gusbcfg 0x00000308 phyif 1 utmisel 0 srp 1 hnp 1 forcehost 0 "
	    "forcedev 0");

	usb_fmt_gotgctl(buf, sizeof buf, 0x00190000);
	seq("gotgctl", buf,
	    "gotgctl 0x00190000 conid 1 asesvld 0 bsesvld 1 otgver 1");

	usb_fmt_gintsts(buf, sizeof buf, 0x00000000);
	seq("gintsts", buf,
	    "gintsts 0x00000000 mode device usbreset 0 enumdone 0 suspend 0");
	usb_fmt_gintsts(buf, sizeof buf, 0x00000001);
	seq("gintsts host", buf,
	    "gintsts 0x00000001 mode host usbreset 0 enumdone 0 suspend 0");

	usb_fmt_dctl(buf, sizeof buf, 0x00000002);
	seq("dctl", buf, "dctl 0x00000002 sftdiscon 1");
	usb_fmt_dcfg(buf, sizeof buf, 0x00000000);
	seq("dcfg", buf, "dcfg 0x00000000 devspd 0(hs) devaddr 0 perfrint 0");
	usb_fmt_dsts(buf, sizeof buf, 0x00000000);
	seq("dsts", buf, "dsts 0x00000000 suspend 0 enumspd 0(hs) soffn 0");

	usb_fmt_usbref(buf, sizeof buf, 0x00000000);
	seq("usbref 12", buf, "usbref 0x00000000 clk 12m");
	usb_fmt_usbref(buf, sizeof buf, 0x00000001);
	seq("usbref 24", buf, "usbref 0x00000001 clk 24m");

	usb_fmt_ahb(buf, sizeof buf, 0x00000011, 0x000000e0);
	seq("ahb", buf,
	    "ahb eb 0x00000011 usb 1 rst 0x000000e0 usb 1 utmi 1 phy 1");

	usb_fmt_gpio(buf, sizeof buf, 1, 0, 1, 1, 0, 0);
	seq("gpio72", buf, "gpio72 data 1 dir 0 dmsk 1 inen 1 ris 0 mis 0");
	usb_fmt_aeic(buf, sizeof buf, 1, 0, 1);
	seq("aeic0", buf, "aeic0 data 1 ris 0 mis 1");

	seq("muic ok", (usb_fmt_muic(buf, sizeof buf, "chip", 0, 0x01), buf),
	    "muic chip 0x01 (ok)");
	seq("muic err", (usb_fmt_muic(buf, sizeof buf, "chip", -1, 0), buf),
	    "muic chip (err -1)");

	seq("cable sdp", (char *)sm5504_cable_name(0x04), "SDP");
	seq("cable otg", (char *)sm5504_cable_name(0x01), "OTG");
	seq("cable none", (char *)sm5504_cable_name(0x00), "none");
	seq("cable multi", (char *)sm5504_cable_name(0x44), "SDP|DCP");
	seq("adc usb", (char *)sm5504_adc_name(0x1f), "USB");
	seq("adc uart", (char *)sm5504_adc_name(0x16), "UART");
	seq("adc unknown", (char *)sm5504_adc_name(0x03), "");

	/* Full SMBus register read: address write, register, repeated start,
	 * read address, one byte, NACK. */
	{
		Slave s;
		UsbBus b;
		unsigned char v = 0;
		int rc;

		memset(&s, 0, sizeof s);
		s.sda = s.scl = 1;
		s.data = 0x5a;
		b.set = slave_set;
		b.get = slave_get;
		b.delay = slave_delay;
		b.aux = &s;
		rc = usb_smbus_read(&b, 0x14, 0x01, &v);
		eq("smbus rc", rc, 0);
		eq("smbus value", v, 0x5a);
		eq("smbus bytes", s.nseen, 3);
		eq("smbus addr w", s.seen[0], 0x28);
		eq("smbus reg", s.seen[1], 0x01);
		eq("smbus addr r", s.seen[2], 0x29);
	}
	/* A slave that does not acknowledge must be reported. */
	{
		Slave s;
		UsbBus b;
		unsigned char v = 0;
		int rc;

		memset(&s, 0, sizeof s);
		s.sda = s.scl = 1;
		s.nack = 1;
		s.data = 0x11;
		b.set = slave_set;
		b.get = slave_get;
		b.delay = slave_delay;
		b.aux = &s;
		rc = usb_smbus_read(&b, 0x14, 0x07, &v);
		eq("smbus nack rc", rc, -1);
		eq("smbus nack value", v, 0);
	}

	/* PHY tune fields, vendor __regs_ap_apb.h:87-97, value from the
	 * goyave DTS at sprd-scx35_goyave3g_rev04.dts:569. */
	{
		unsigned v = 0x44073135;

		eq("tune otg", usb_phytune_field(v, UsbTuneOtg), 4);
		eq("tune compdis", usb_phytune_field(v, UsbTuneCompdis), 4);
		eq("tune preemppulse",
		    usb_phytune_field(v, UsbTunePreempPulse), 0);
		eq("tune txrest", usb_phytune_field(v, UsbTuneTxRest), 1);
		eq("tune txhsxv", usb_phytune_field(v, UsbTuneTxHsxv), 3);
		eq("tune txvref", usb_phytune_field(v, UsbTuneTxVref), 3);
		eq("tune preempamp",
		    usb_phytune_field(v, UsbTunePreempAmp), 0);
		eq("tune txrise", usb_phytune_field(v, UsbTuneTxRise), 1);
		eq("tune txfsls", usb_phytune_field(v, UsbTuneTxFsls), 3);
		eq("tune sqrx", usb_phytune_field(v, UsbTuneSqrx), 5);
	}

	/* AP clock block vs APB register block (__hardware-sc8830.h:427,431). */
	eq("refcfg goyave", usb_refcfg_addr(1), 0x71200060);
	eq("refcfg virt", usb_refcfg_addr(0), 0x90080060);

	/* Address-only scan finds exactly 0x14. */
	{
		Slave s;
		UsbBus b;
		unsigned char found[8];
		int n;

		memset(&s, 0, sizeof s);
		s.sda = s.scl = 1;
		s.ackaddr = 0x14;
		b.set = slave_set;
		b.get = slave_get;
		b.delay = slave_delay;
		b.aux = &s;
		n = usb_smbus_scan(&b, found, sizeof found);
		eq("scan n", n, 1);
		eq("scan addr", found[0], 0x14);
	}

	/* Recovery clocks SDA free after three rising edges. */
	{
		Rec r;
		UsbBus b;
		int rc;

		memset(&r, 0, sizeof r);
		r.sda = 0;
		r.scl = 1;
		b.set = rec_set;
		b.get = rec_get;
		b.delay = rec_delay;
		b.aux = &r;
		rc = usb_i2c_recover(&b);
		eq("recover rc", rc, 0);
		if(r.rising < 3){
			printf("FAIL recover clocks %d\n", r.rising);
			fails++;
		}
	}

	/* MUIC pin power: vddsim2 PD/voltage + pin-switch 3.3 V select. */
	{
		MuicPowerOp o[8];
		int n;

		n = usbmuic_power_seq(o, 8);
		eq("muicpow n", n, 5);
		eq("muicpow pd op", o[0].op, MuicPowClear);
		eq("muicpow pd off", o[0].off, 0x14);
		eq("muicpow pd val", o[0].val, 1 << 3);
		eq("muicpow v clr", o[1].val, 0xff00);
		eq("muicpow v set", o[2].val, 0xd200);
		eq("muicpow pin", o[3].bank, MuicBankPin);
		eq("muicpow pin off", o[3].off, 0x10);
		eq("muicpow pin bit", o[3].val, 1 << 4);
		eq("muicpow delay", o[4].val, 50000);
	}

	if(fails)
		printf("%d usb probe case(s) FAILED\n", fails);
	else
		printf("all usb probe cases PASS\n");
	return fails != 0;
}
