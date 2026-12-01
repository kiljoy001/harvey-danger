#ifndef HARVEY_USBPOWER_H
#define HARVEY_USBPOWER_H

/*
 * Pure USB power/clock/reset/PHY-tune sequence, from
 * doc/boards/goyave/usb-gadget-bringup.md and usb_hw.c:243-263.
 * Banks are the four SC8830 blocks; the driver maps them to physical
 * bases.  No hardware access here.
 */

enum {
	UsbBankAna = 0,
	UsbBankAon,
	UsbBankAhb,
	UsbBankApb,
};

enum {
	UsbPowSet = 0,		/* read/OR/write */
	UsbPowClear,		/* read/AND ~val/write */
	UsbPowWrite,		/* raw write */
	UsbPowDelay,		/* delay val microseconds */
	UsbPhyTuneVal = 0x44073135,	/* DTS:569; usb_hw.c:150-172 */
};

typedef struct UsbPowerOp UsbPowerOp;
struct UsbPowerOp {
	int op;
	int bank;
	unsigned off;
	unsigned val;
};

/* Returns 12, or -1 if max is too small. */
int	usbpower_seq(UsbPowerOp *, int max);

#endif
