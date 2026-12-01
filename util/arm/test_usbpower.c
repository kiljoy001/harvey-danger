#include <stdio.h>
#include "usbpower.h"

static int fails;

static void
op(char *what, UsbPowerOp *o, int i, int kind, int bank, unsigned off,
	unsigned val)
{
	if(o[i].op != kind || o[i].bank != bank || o[i].off != off ||
	   o[i].val != val){
		printf("FAIL %-18s [%d] op %d bank %d off %#x val %#x\n",
			what, i, o[i].op, o[i].bank, o[i].off, o[i].val);
		fails++;
	}
}

int
main(void)
{
	UsbPowerOp o[16];
	int n;

	n = usbpower_seq(o, 16);
	if(n != 12){
		printf("FAIL %-18s got %d want 12\n", "count", n);
		fails++;
	}
	op("ldo pd", o, 0, UsbPowClear, UsbBankAna, 0x14, 1 << 8);
	op("ldo v clr", o, 1, UsbPowClear, UsbBankAna, 0x3c, 0xff);
	op("ldo v set", o, 2, UsbPowSet, UsbBankAna, 0x3c, 0xd2);
	op("ldo delay", o, 3, UsbPowDelay, 0, 0, 10000);
	op("phy pd", o, 4, UsbPowClear, UsbBankAon, 0x60, 1 << 0);
	op("usb eb", o, 5, UsbPowSet, UsbBankAhb, 0x00, 1 << 4);
	op("clk delay", o, 6, UsbPowDelay, 0, 0, 2000);
	op("rst set", o, 7, UsbPowSet, UsbBankAhb, 0x04, 0xe0);
	op("rst delay", o, 8, UsbPowDelay, 0, 0, 5000);
	op("rst clr", o, 9, UsbPowClear, UsbBankAhb, 0x04, 0xe0);
	op("rel delay", o, 10, UsbPowDelay, 0, 0, 3000);
	op("tune", o, 11, UsbPowWrite, UsbBankApb, 0x08, 0x44073135);

	if(fails)
		printf("%d usbpower case(s) FAILED\n", fails);
	else
		printf("all usbpower cases PASS\n");
	return fails != 0;
}
