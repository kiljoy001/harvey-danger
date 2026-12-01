#include "usbpower.h"

static int
addop(UsbPowerOp *ops, int max, int n, int op, int bank, unsigned off,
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

/*
 * usb_hw.c:243-263 order: LDO (10 ms), module/clock (2 ms), resets
 * (5 ms/3 ms), then the PHY tune.  ANA 0x40038814/0x4003883c,
 * AON 0x402e0060, AHB 0x20d00000/0x20d00004, APB 0x71300008.
 */
int
usbpower_seq(UsbPowerOp *ops, int max)
{
	int n = 0;

	if(ops == 0)
		return -1;
	n = addop(ops, max, n, UsbPowSet, UsbBankAon, 0x00, 1 << 16);
	n = addop(ops, max, n, UsbPowDelay, 0, 0, 10);
	n = addop(ops, max, n, UsbPowClear, UsbBankAna, 0x14, 1 << 8);
	n = addop(ops, max, n, UsbPowClear, UsbBankAna, 0x3c, 0xff);
	n = addop(ops, max, n, UsbPowSet, UsbBankAna, 0x3c, 0xd2);
	n = addop(ops, max, n, UsbPowDelay, 0, 0, 10000);
	n = addop(ops, max, n, UsbPowClear, UsbBankAon, 0x60, 1 << 0);
	n = addop(ops, max, n, UsbPowSet, UsbBankAhb, 0x00, 1 << 4);
	n = addop(ops, max, n, UsbPowDelay, 0, 0, 2000);
	n = addop(ops, max, n, UsbPowSet, UsbBankAhb, 0x04, 0xe0);
	n = addop(ops, max, n, UsbPowDelay, 0, 0, 5000);
	n = addop(ops, max, n, UsbPowClear, UsbBankAhb, 0x04, 0xe0);
	n = addop(ops, max, n, UsbPowDelay, 0, 0, 3000);
	n = addop(ops, max, n, UsbPowWrite, UsbBankApb, 0x08, UsbPhyTuneVal);
	return n;
}
