#ifndef HARVEY_USBPROBE_H
#define HARVEY_USBPROBE_H

/*
 * Read-only USB probe: the parts that can be tested on the host.
 *
 * The bit-banged I2C transport is modelled as line operations so a host
 * test can drive it against a fake slave.  The formatters write plain text
 * into a caller buffer and use no libc, so the same code runs in the kernel
 * and in util/arm/test_usbprobe.c.
 */

typedef struct UsbBus UsbBus;
struct UsbBus {
	void (*set)(UsbBus *, int line, int level); /* 0 = drive low, 1 = release */
	int  (*get)(UsbBus *, int line);
	void (*delay)(UsbBus *);
	void *aux;
};

enum {
	UsbSda,
	UsbScl,
};

void	usb_i2c_start(UsbBus *);
void	usb_i2c_stop(UsbBus *);
int	usb_i2c_put(UsbBus *, unsigned char b);	/* 0 ack, 1 nack */
int	usb_i2c_get(UsbBus *, unsigned char *b, int ack);
int	usb_smbus_read(UsbBus *, int addr, unsigned char reg,
		unsigned char *val);		/* 0, -1 addr, -2 read addr */
int	usb_i2c_recover(UsbBus *);		/* 9 clocks if SDA is low */
int	usb_smbus_scan(UsbBus *, unsigned char *found, int max);

/*
 * MUIC pin-power bring-up: pins 150/151 are group 4 of the sprd,pinctrl
 * map = vddsim2 (stock.dts:1700-1706; pin_switch.c:415-450).  Enable the
 * rail and its 3.3 V pad select before any MUIC read.
 */
enum {
	MuicPowClear = 0,
	MuicPowSet,
	MuicPowDelay,
};

enum {
	MuicBankAna = 0,
	MuicBankPin,
};

typedef struct MuicPowerOp MuicPowerOp;
struct MuicPowerOp {
	int op;
	int bank;
	unsigned off;
	unsigned val;
};

int	usbmuic_power_seq(MuicPowerOp *, int max);

/*
 * ADI readback mask: adi.c:__adi_init() derives it from GSSI_CFG0
 * (0x4003001c).  Pure so the formula is tested rather than guessed.
 */
unsigned adi_readback_mask(unsigned gssi_cfg0);

/* Decoders; return the length written, or -1 if the buffer is too small. */
int	usb_fmt_snpsid(char *, int, unsigned);
int	usb_fmt_ghwcfg2(char *, int, unsigned);
int	usb_fmt_ghwcfg3(char *, int, unsigned);
int	usb_fmt_ghwcfg4(char *, int, unsigned);
int	usb_fmt_gusbcfg(char *, int, unsigned);
int	usb_fmt_gotgctl(char *, int, unsigned);
int	usb_fmt_gintsts(char *, int, unsigned);
int	usb_fmt_dctl(char *, int, unsigned);
int	usb_fmt_dcfg(char *, int, unsigned);
int	usb_fmt_dsts(char *, int, unsigned);
int	usb_fmt_usbref(char *, int, unsigned);

/*
 * PHY tune fields (vendor __regs_ap_apb.h:87-97).  The goyave DTS value is
 * 0x44073135 (sprd-scx35_goyave3g_rev04.dts:569).  The decoder is pure so
 * the field positions are tested rather than copied from a table.
 */
enum {
	UsbTuneOtg,
	UsbTuneCompdis,
	UsbTunePreempPulse,
	UsbTuneTxRest,
	UsbTuneTxHsxv,
	UsbTuneTxVref,
	UsbTunePreempAmp,
	UsbTuneTxRise,
	UsbTuneTxFsls,
	UsbTuneSqrx,
};
unsigned usb_phytune_field(unsigned v, int field);
int	usb_fmt_phytune(char *, int, unsigned);

/*
 * USB_REF_CFG is in the AP clock block: 0x71200060 on goyave.  The APB
 * register block (0x71300000) is a different window; reading +0x60 there
 * is an unrelated register.  board: 1 = goyave, 0 = QEMU virt.
 */
unsigned usb_refcfg_addr(int board);
int	usb_fmt_ahb(char *, int, unsigned eb, unsigned rst);
int	usb_fmt_gpio(char *, int, unsigned data, unsigned dir, unsigned dmsk,
		unsigned inen, unsigned ris, unsigned mis);
int	usb_fmt_aeic(char *, int, unsigned data, unsigned ris, unsigned mis);
int	usb_fmt_muic(char *, int, const char *name, int rc, unsigned v);

const char *sm5504_cable_name(unsigned device1);
const char *sm5504_adc_name(unsigned adc);

#endif
