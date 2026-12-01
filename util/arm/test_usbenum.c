#include <stdio.h>
#include <string.h>
#include "usbenum.h"

static int fails;

static void
eq(char *what, unsigned got, unsigned want)
{
	if(got != want){
		printf("FAIL %-22s got %#x want %#x\n", what, got, want);
		fails++;
	}
}

static void
op(char *what, UsbInitOp *o, int i, int kind, unsigned reg, unsigned val)
{
	eq(what, (unsigned)o[i].op, (unsigned)kind);
	eq(what, o[i].reg, reg);
	eq(what, o[i].val, val);
}

int
main(void)
{
	UsbGadget g;
	UsbSetup u;
	UsbInitOp o[8];
	unsigned char d[64];
	int n;

	memset(&g, 0, sizeof g);
	memset(d, 0, sizeof d);

	/* Not configured: no endpoint activation. */
	eq("before cfg", (unsigned)usbenum_config_ops(&g, o, 8),
		(unsigned)-1);

	/* Addressed, then configured, through the tested setup machine. */
	u = (UsbSetup){ 0x00, UsbReqSetAddress, 5, 0, 0 };
	eq("addr rc", (unsigned)usbgadget_setup(&g, &u, d, sizeof d, &n),
		UsbSetupOk);
	eq("addr", g.address, 5);
	eq("addr cfg", g.configured, 0);
	u = (UsbSetup){ 0x00, UsbReqSetConfiguration, UsbConfigValue, 0, 0 };
	eq("cfg rc", (unsigned)usbgadget_setup(&g, &u, d, sizeof d, &n),
		UsbSetupOk);
	eq("cfg", g.configured, UsbConfigValue);

	/* Full speed: FIFO 4/5 and the three DEPCTL activations. */
	n = usbenum_config_ops(&g, o, 8);
	eq("fs ops", n, 5);
	op("fifo4", o, 0, UsbInitWrite, UsbRegDtxfiz4, 0x03000c30);
	op("fifo5", o, 1, UsbInitWrite, UsbRegDtxfiz5, 0x03000f30);
	op("notify", o, 2, UsbInitWrite, UsbRegDiepctl1, 0x114c800a);
	op("bulk in", o, 3, UsbInitWrite, UsbRegDiepctl2, 0x11088040);
	op("bulk out", o, 4, UsbInitWrite, UsbRegDoepctl2, 0x10088040);

	/* High speed: 512-byte bulk packets, same notify. */
	g.highspeed = 1;
	n = usbenum_config_ops(&g, o, 8);
	eq("hs ops", n, 5);
	op("hs bulk in", o, 3, UsbInitWrite, UsbRegDiepctl2, 0x11088200);
	op("hs bulk out", o, 4, UsbInitWrite, UsbRegDoepctl2, 0x10088200);
	op("hs notify", o, 2, UsbInitWrite, UsbRegDiepctl1, 0x114c800a);

	/* Buffer too small is reported, not overrun. */
	eq("small buf", (unsigned)usbenum_config_ops(&g, o, 4),
		(unsigned)-1);

	/* Connect: clear SftDiscon, re-arm EP0 OUT. */
	n = usbenum_connect_seq(o, 8);
	eq("connect n", n, 3);
	op("connect sftdiscon", o, 0, UsbInitAnd, UsbRegDctl, UsbDctlSftDiscon);
	op("connect ep0 size", o, 1, UsbInitWrite, UsbRegDoeptsiz0,
		UsbDoeptsiz0);
	op("connect ep0 arm", o, 2, UsbInitWrite, UsbRegDoepctl0,
		UsbDoepctl0Arm);

	/* SET_ADDRESS -> DCFG.DevAddr clear/set; SET_CONFIG -> EP ops. */
	memset(&g, 0, sizeof g);
	u = (UsbSetup){ 0x00, UsbReqSetAddress, 5, 0, 0 };
	eq("setup addr rc", usbgadget_setup(&g, &u, d, sizeof d, &n),
		UsbSetupOk);
	n = usbenum_setup_ops(&g, &u, o, 8);
	eq("addr ops", n, 2);
	op("addr clr", o, 0, UsbInitAnd, UsbRegDcfg, 0x3f8);
	op("addr set", o, 1, UsbInitOr, UsbRegDcfg, 5 << 3);
	u = (UsbSetup){ 0x00, UsbReqSetConfiguration, UsbConfigValue, 0, 0 };
	eq("setup cfg rc", usbgadget_setup(&g, &u, d, sizeof d, &n),
		UsbSetupOk);
	n = usbenum_setup_ops(&g, &u, o, 8);
	eq("cfg ops", n, 5);
	op("cfg fifo4", o, 0, UsbInitWrite, UsbRegDtxfiz4, 0x03000c30);
	u = (UsbSetup){ 0x80, UsbReqGetDescriptor, 0x0100, 0, 64 };
	n = usbenum_setup_ops(&g, &u, o, 8);
	eq("desc ops", n, 0);

	if(fails)
		printf("%d usbenum case(s) FAILED\n", fails);
	else
		printf("all usbenum cases PASS\n");
	return fails != 0;
}
