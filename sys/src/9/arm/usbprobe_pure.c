#include "usbprobe.h"

/*
 * Pure parts of the read-only USB probe, driven by util/arm/test_usbprobe.c.
 *
 * Field positions are from the vendor DWC OTG register definitions
 * (vendor-usb/drivers/usb/gadget/dwc_otg/dwc_otg_regs.h), the I2C bit-bang
 * timing from the board DTS (i2c-gpio,delay-us), and the ADI readback mask
 * formula from vendor-sc/adi.c:__adi_init().
 *
 * No libc: the same object is linked into the kernel.
 */

/* ---- small formatter --------------------------------------------------- */

static void
ps(char *b, int n, int *ip, const char *s)
{
	int i = *ip;

	if(n <= 0)
		return;
	while(*s && i < n - 1)
		b[i++] = *s++;
	b[i] = 0;
	*ip = i;
}

static void
pd(char *b, int n, int *ip, unsigned v)
{
	char t[12];
	int k = 0, i = *ip;

	if(n <= 0)
		return;
	if(v == 0)
		t[k++] = '0';
	while(v != 0){
		t[k++] = '0' + v % 10;
		v /= 10;
	}
	while(k > 0 && i < n - 1)
		b[i++] = t[--k];
	b[i] = 0;
	*ip = i;
}

static void
px(char *b, int n, int *ip, unsigned v, int digits)
{
	static char hex[] = "0123456789abcdef";
	int i = *ip, sh;

	if(n <= 0)
		return;
	for(sh = (digits - 1) * 4; sh >= 0; sh -= 4)
		if(i < n - 1)
			b[i++] = hex[(v >> sh) & 0xf];
	b[i] = 0;
	*ip = i;
}

static void
pf(char *b, int n, int *ip, const char *name, unsigned v)
{
	ps(b, n, ip, " ");
	ps(b, n, ip, name);
	ps(b, n, ip, " ");
	pd(b, n, ip, v);
}

static const char *
archname(unsigned v)
{
	switch(v){
	case 0: return "slave";
	case 1: return "extdma";
	case 2: return "intdma";
	}
	return "?";
}

static const char *
phyname(unsigned v)
{
	switch(v){
	case 0: return "none";
	case 1: return "utmi";
	case 2: return "ulpi";
	}
	return "utmi+ulpi";
}

static const char *
spdname(unsigned v)
{
	switch(v){
	case 0: return "hs";
	case 1: return "fs";
	case 2: return "ls";
	}
	return "fs48";
}

/* ---- register decoders ------------------------------------------------- */

int
usb_fmt_snpsid(char *b, int n, unsigned v)
{
	int i = 0;

	ps(b, n, &i, "snpsid 0x");
	px(b, n, &i, v, 8);
	ps(b, n, &i, (v & 0xfffff000u) == 0x4f542000u ? " ok" : " bad");
	return i;
}

int
usb_fmt_ghwcfg2(char *b, int n, unsigned v)
{
	int i = 0;
	unsigned a;

	ps(b, n, &i, "ghwcfg2 0x");
	px(b, n, &i, v, 8);
	pf(b, n, &i, "opmode", v & 7);
	a = (v >> 3) & 3;
	ps(b, n, &i, " arch ");
	pd(b, n, &i, a);
	ps(b, n, &i, "(");
	ps(b, n, &i, archname(a));
	ps(b, n, &i, ") hsphy ");
	a = (v >> 6) & 3;
	pd(b, n, &i, a);
	ps(b, n, &i, "(");
	ps(b, n, &i, phyname(a));
	ps(b, n, &i, ")");
	pf(b, n, &i, "fsphy", (v >> 8) & 3);
	pf(b, n, &i, "devep", (v >> 10) & 0xf);
	pf(b, n, &i, "dynfifo", (v >> 19) & 1);
	return i;
}

int
usb_fmt_ghwcfg3(char *b, int n, unsigned v)
{
	int i = 0;

	ps(b, n, &i, "ghwcfg3 0x");
	px(b, n, &i, v, 8);
	pf(b, n, &i, "dfifo", (v >> 16) & 0xffff);
	pf(b, n, &i, "lpm", (v >> 15) & 1);
	pf(b, n, &i, "bc", (v >> 14) & 1);
	pf(b, n, &i, "i2c", (v >> 8) & 1);
	return i;
}

int
usb_fmt_ghwcfg4(char *b, int n, unsigned v)
{
	int i = 0;

	ps(b, n, &i, "ghwcfg4 0x");
	px(b, n, &i, v, 8);
	pf(b, n, &i, "ineps", (v >> 26) & 0xf);
	pf(b, n, &i, "ctrleps", (v >> 16) & 0xf);
	pf(b, n, &i, "perioin", v & 0xf);
	pf(b, n, &i, "dedfifo", (v >> 25) & 1);
	pf(b, n, &i, "utmi16", ((v >> 14) & 3) == 1);
	pf(b, n, &i, "descdma", (v >> 30) & 1);
	return i;
}

int
usb_fmt_gusbcfg(char *b, int n, unsigned v)
{
	int i = 0;

	ps(b, n, &i, "gusbcfg 0x");
	px(b, n, &i, v, 8);
	pf(b, n, &i, "phyif", (v >> 3) & 1);
	pf(b, n, &i, "utmisel", (v >> 4) & 1);
	pf(b, n, &i, "srp", (v >> 8) & 1);
	pf(b, n, &i, "hnp", (v >> 9) & 1);
	pf(b, n, &i, "forcehost", (v >> 29) & 1);
	pf(b, n, &i, "forcedev", (v >> 30) & 1);
	return i;
}

int
usb_fmt_gotgctl(char *b, int n, unsigned v)
{
	int i = 0;

	ps(b, n, &i, "gotgctl 0x");
	px(b, n, &i, v, 8);
	pf(b, n, &i, "conid", (v >> 16) & 1);
	pf(b, n, &i, "asesvld", (v >> 18) & 1);
	pf(b, n, &i, "bsesvld", (v >> 19) & 1);
	pf(b, n, &i, "otgver", (v >> 20) & 1);
	return i;
}

int
usb_fmt_gintsts(char *b, int n, unsigned v)
{
	int i = 0;

	ps(b, n, &i, "gintsts 0x");
	px(b, n, &i, v, 8);
	ps(b, n, &i, (v & 1) ? " mode host" : " mode device");
	pf(b, n, &i, "usbreset", (v >> 12) & 1);
	pf(b, n, &i, "enumdone", (v >> 13) & 1);
	pf(b, n, &i, "suspend", (v >> 11) & 1);
	return i;
}

int
usb_fmt_dctl(char *b, int n, unsigned v)
{
	int i = 0;

	ps(b, n, &i, "dctl 0x");
	px(b, n, &i, v, 8);
	pf(b, n, &i, "sftdiscon", (v >> 1) & 1);
	return i;
}

int
usb_fmt_dcfg(char *b, int n, unsigned v)
{
	int i = 0;
	unsigned s = v & 3;

	ps(b, n, &i, "dcfg 0x");
	px(b, n, &i, v, 8);
	ps(b, n, &i, " devspd ");
	pd(b, n, &i, s);
	ps(b, n, &i, "(");
	ps(b, n, &i, spdname(s));
	ps(b, n, &i, ")");
	pf(b, n, &i, "devaddr", (v >> 4) & 0x7f);
	pf(b, n, &i, "perfrint", (v >> 24) & 3);
	return i;
}

int
usb_fmt_dsts(char *b, int n, unsigned v)
{
	int i = 0;
	unsigned s = (v >> 1) & 3;

	ps(b, n, &i, "dsts 0x");
	px(b, n, &i, v, 8);
	pf(b, n, &i, "suspend", v & 1);
	ps(b, n, &i, " enumspd ");
	pd(b, n, &i, s);
	ps(b, n, &i, "(");
	ps(b, n, &i, spdname(s));
	ps(b, n, &i, ")");
	pf(b, n, &i, "soffn", (v >> 8) & 0x3fff);
	return i;
}

int
usb_fmt_usbref(char *b, int n, unsigned v)
{
	int i = 0;

	ps(b, n, &i, "usbref 0x");
	px(b, n, &i, v, 8);
	ps(b, n, &i, (v & 1) ? " clk 24m" : " clk 12m");
	return i;
}

/*
 * USB_REF_CFG is at AP clock base + 0x60.  The AP clock block is
 * 0x71200000 (SPRD_APBCKG_PHYS, __hardware-sc8830.h:427-428); the APB
 * register block is 0x71300000 (:431-432).  Reading 0x71300060 reads an
 * unrelated APB register, which is the bug this function prevents.
 */
unsigned
usb_refcfg_addr(int board)
{
	return board ? 0x71200060 : 0x90080060;
}

/*
 * PHY tune fields, vendor __regs_ap_apb.h:87-97.  The DTS value 0x44073135
 * decodes to OTG=4, COMPDIS=4, PREEMPPULSE=0, TXREST=1, TXHSXV=3,
 * TXVREF=3, PREEMPAMP=0, TXRISE=1, TXFSLS=3, SQRX=5.
 */
unsigned
usb_phytune_field(unsigned v, int field)
{
	switch(field){
	case UsbTuneOtg:	return (v >> 28) & 7;
	case UsbTuneCompdis:	return (v >> 24) & 7;
	case UsbTunePreempPulse:	return (v >> 20) & 1;
	case UsbTuneTxRest:	return (v >> 18) & 3;
	case UsbTuneTxHsxv:	return (v >> 16) & 3;
	case UsbTuneTxVref:	return (v >> 12) & 0xf;
	case UsbTunePreempAmp:	return (v >> 10) & 3;
	case UsbTuneTxRise:	return (v >> 8) & 3;
	case UsbTuneTxFsls:	return (v >> 4) & 0xf;
	case UsbTuneSqrx:	return v & 7;
	}
	return 0;
}

int
usb_fmt_phytune(char *b, int n, unsigned v)
{
	int i = 0;

	ps(b, n, &i, "phytune 0x");
	px(b, n, &i, v, 8);
	pf(b, n, &i, "otg", usb_phytune_field(v, UsbTuneOtg));
	pf(b, n, &i, "compdis", usb_phytune_field(v, UsbTuneCompdis));
	pf(b, n, &i, "preemppulse",
		usb_phytune_field(v, UsbTunePreempPulse));
	pf(b, n, &i, "txrest", usb_phytune_field(v, UsbTuneTxRest));
	pf(b, n, &i, "txhsxv", usb_phytune_field(v, UsbTuneTxHsxv));
	pf(b, n, &i, "txvref", usb_phytune_field(v, UsbTuneTxVref));
	pf(b, n, &i, "preempamp", usb_phytune_field(v, UsbTunePreempAmp));
	pf(b, n, &i, "txrise", usb_phytune_field(v, UsbTuneTxRise));
	pf(b, n, &i, "txfsls", usb_phytune_field(v, UsbTuneTxFsls));
	pf(b, n, &i, "sqrx", usb_phytune_field(v, UsbTuneSqrx));
	return i;
}

int
usb_fmt_ahb(char *b, int n, unsigned eb, unsigned rst)
{
	int i = 0;

	ps(b, n, &i, "ahb eb 0x");
	px(b, n, &i, eb, 8);
	pf(b, n, &i, "usb", (eb >> 4) & 1);
	ps(b, n, &i, " rst 0x");
	px(b, n, &i, rst, 8);
	pf(b, n, &i, "usb", (rst >> 5) & 1);
	pf(b, n, &i, "utmi", (rst >> 6) & 1);
	pf(b, n, &i, "phy", (rst >> 7) & 1);
	return i;
}

int
usb_fmt_gpio(char *b, int n, unsigned data, unsigned dir, unsigned dmsk,
	unsigned inen, unsigned ris, unsigned mis)
{
	int i = 0;

	ps(b, n, &i, "gpio72");
	pf(b, n, &i, "data", data);
	pf(b, n, &i, "dir", dir);
	pf(b, n, &i, "dmsk", dmsk);
	pf(b, n, &i, "inen", inen);
	pf(b, n, &i, "ris", ris);
	pf(b, n, &i, "mis", mis);
	return i;
}

int
usb_fmt_aeic(char *b, int n, unsigned data, unsigned ris, unsigned mis)
{
	int i = 0;

	ps(b, n, &i, "aeic0");
	pf(b, n, &i, "data", data);
	pf(b, n, &i, "ris", ris);
	pf(b, n, &i, "mis", mis);
	return i;
}

int
usb_fmt_muic(char *b, int n, const char *name, int rc, unsigned v)
{
	int i = 0;

	ps(b, n, &i, "muic ");
	ps(b, n, &i, name);
	if(rc < 0){
		ps(b, n, &i, " (err -");
		pd(b, n, &i, (unsigned)(-rc));
		ps(b, n, &i, ")");
	}else{
		ps(b, n, &i, " 0x");
		px(b, n, &i, v & 0xff, 2);
		ps(b, n, &i, " (ok)");
	}
	return i;
}

const char *
sm5504_cable_name(unsigned d)
{
	static char buf[24];
	static const struct { unsigned bit; const char *name; } tab[] = {
		{ 0x01, "OTG" },
		{ 0x04, "SDP" },
		{ 0x08, "UART" },
		{ 0x20, "CDP" },
		{ 0x40, "DCP" },
	};
	const char *s;
	unsigned k;
	int i = 0;

	if(d == 0)
		return "none";
	for(k = 0; k < sizeof tab / sizeof tab[0]; k++){
		if((d & tab[k].bit) == 0)
			continue;
		if(i != 0 && i < (int)sizeof buf - 1)
			buf[i++] = '|';
		for(s = tab[k].name; *s != 0 && i < (int)sizeof buf - 1; s++)
			buf[i++] = *s;
	}
	buf[i] = 0;
	if(i == 0)
		return "?";
	return buf;
}

const char *
sm5504_adc_name(unsigned adc)
{
	switch(adc){
	case 0x00: return "OTG";
	case 0x16: return "UART";
	case 0x1f: return "USB";
	}
	return "";
}

/* ---- ADI readback mask ------------------------------------------------- */

/*
 * adi.c:__adi_init(), SC8830 branch: the readback address field width comes
 * from GSSI_CFG0, and the mask is (1 << (n + 2)) - 1 with
 * n = (cfg & 0x3f) - ((cfg >> 11) & 0x1f) - 1.
 */
unsigned
adi_readback_mask(unsigned cfg)
{
	int n, sh;
	unsigned v;

	n = (int)(cfg & 0x3f) - (int)((cfg >> 11) & 0x1f) - 1;
	sh = n + 2;
	if(sh < 0)
		sh = 0;
	if(sh > 31)
		sh = 31;
	v = 1u << sh;
	return v - 1;
}

/* ---- bit-banged I2C ---------------------------------------------------- */

static void
line(UsbBus *b, int l, int v)
{
	b->set(b, l, v);
	if(b->delay != 0)
		b->delay(b);
}

void
usb_i2c_start(UsbBus *b)
{
	line(b, UsbSda, 1);
	line(b, UsbScl, 1);
	line(b, UsbSda, 0);		/* START: SDA falls while SCL high */
	line(b, UsbScl, 0);
}

void
usb_i2c_stop(UsbBus *b)
{
	line(b, UsbSda, 0);
	line(b, UsbScl, 1);
	line(b, UsbSda, 1);		/* STOP: SDA rises while SCL high */
}

int
usb_i2c_put(UsbBus *b, unsigned char v)
{
	int i, ack;

	for(i = 7; i >= 0; i--){
		line(b, UsbSda, (v >> i) & 1);
		line(b, UsbScl, 1);
		line(b, UsbScl, 0);
	}
	line(b, UsbSda, 1);		/* release for the ack */
	line(b, UsbScl, 1);
	ack = b->get(b, UsbSda) & 1;
	line(b, UsbScl, 0);
	return ack;
}

int
usb_i2c_get(UsbBus *b, unsigned char *vp, int ack)
{
	int i;
	unsigned v = 0;

	for(i = 0; i < 8; i++){
		line(b, UsbSda, 1);
		line(b, UsbScl, 1);
		v = (v << 1) | (b->get(b, UsbSda) & 1);
		line(b, UsbScl, 0);
	}
	line(b, UsbSda, ack ? 0 : 1);
	line(b, UsbScl, 1);
	line(b, UsbScl, 0);
	line(b, UsbSda, 1);
	*vp = v;
	return 0;
}

/*
 * One register read: START, address write, register byte, repeated START,
 * address read, one byte, NACK, STOP.  Returns 0, -1 (no ack on the write
 * address) or -2 (no ack on the read address).
 */
int
usb_smbus_read(UsbBus *b, int addr, unsigned char reg, unsigned char *val)
{
	usb_i2c_start(b);
	if(usb_i2c_put(b, (unsigned char)((addr << 1) | 0)) != 0){
		usb_i2c_stop(b);
		return -1;
	}
	if(usb_i2c_put(b, reg) != 0){
		usb_i2c_stop(b);
		return -1;
	}
	usb_i2c_start(b);
	if(usb_i2c_put(b, (unsigned char)((addr << 1) | 1)) != 0){
		usb_i2c_stop(b);
		return -2;
	}
	usb_i2c_get(b, val, 0);
	usb_i2c_stop(b);
	return 0;
}

/*
 * Bus recovery: if SDA is held low, clock SCL up to 9 times and issue a
 * STOP.  Vendor i2c-gpio has no explicit recovery in the binding, but a
 * stuck bus from a previous incomplete transfer is the first thing the
 * probe must exclude before it blames the MUIC.
 */
int
usb_i2c_recover(UsbBus *b)
{
	int i;

	if(b == 0 || b->set == 0 || b->get == 0)
		return -1;
	if(b->get(b, UsbSda) & 1){
		line(b, UsbScl, 1);
		return 0;
	}
	for(i = 0; i < 9; i++){
		line(b, UsbScl, 0);
		line(b, UsbScl, 1);
		if(b->get(b, UsbSda) & 1)
			break;
	}
	usb_i2c_stop(b);
	return (b->get(b, UsbSda) & 1) ? 0 : -1;
}

/* Address-only scan (START, address write, STOP); no register/data write. */
int
usb_smbus_scan(UsbBus *b, unsigned char *found, int max)
{
	int a, n = 0;

	if(b == 0 || found == 0 || max <= 0)
		return -1;
	for(a = 0x08; a < 0x78; a++){
		usb_i2c_start(b);
		if(usb_i2c_put(b, (unsigned char)((a << 1) | 0)) == 0 &&
		   n < max)
			found[n++] = a;
		usb_i2c_stop(b);
	}
	return n;
}

/*
 * MUIC power before any read: pins 150/151 are group 4 of the sprd,pinctrl
 * map = vddsim2 (stock.dts:1700-1706; pin_switch.c:415-450).  PD bit 3
 * at 0x40038814, voltage bits 15:8 at 0x4003882c; 3.3 V trim 0xd2.  The
 * pin-switch register 0x40284010 bit 4 selects the high-voltage (3.3 V)
 * branch by clearing it (pin_switch.c:331-345).
 */
static int
muicadd(MuicPowerOp *ops, int max, int n, int op, int bank, unsigned off,
	unsigned val)
{
	if(n < 0 || n >= max)
		return -1;
	ops[n].op = op;
	ops[n].bank = bank;
	ops[n].off = off;
	ops[n].val = val;
	return n + 1;
}

int
usbmuic_power_seq(MuicPowerOp *ops, int max)
{
	int n = 0;

	if(ops == 0)
		return -1;
	n = muicadd(ops, max, n, MuicPowClear, MuicBankAna, 0x14, 1 << 3);
	n = muicadd(ops, max, n, MuicPowClear, MuicBankAna, 0x2c, 0xff00);
	n = muicadd(ops, max, n, MuicPowSet, MuicBankAna, 0x2c, 0xd200);
	n = muicadd(ops, max, n, MuicPowClear, MuicBankPin, 0x10, 1 << 4);
	n = muicadd(ops, max, n, MuicPowDelay, 0, 0, 50000);
	return n;
}
