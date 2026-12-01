#include <stdio.h>
#include <string.h>
#include "usbep0.h"

static int fails;

static void
eq(char *what, int got, int want)
{
	if(got != want){
		printf("FAIL %-22s got %d want %d\n", what, got, want);
		fails++;
	}
}

static int
setup(UsbEp0 *e, int type, int req, int val, int idx, int len)
{
	unsigned char p[8];

	p[0] = type; p[1] = req;
	p[2] = val; p[3] = val >> 8;
	p[4] = idx; p[5] = idx >> 8;
	p[6] = len; p[7] = len >> 8;
	return usbep0_setup(e, p, 8);
}

int
main(void)
{
	UsbEp0 e;
	UsbInitOp o[16];
	unsigned char b[128];
	int n;

	usbep0_init(&e, 1);
	eq("maxpkt", e.maxpkt, 64);

	/* Device descriptor 18 bytes: one short IN, then status OUT. */
	eq("dev setup", setup(&e, 0x80, 6, 0x0100, 0, 64), 0);
	eq("dev state", usbep0_state(&e), UsbEp0DataIn);
	n = usbep0_in(&e, b, sizeof b);
	eq("dev len", n, 18);
	eq("dev b0", b[0], 18);
	eq("dev status", usbep0_state(&e), UsbEp0StatusOut);
	eq("dev zlp", usbep0_out(&e, b, 0), 0);
	eq("dev idle", usbep0_state(&e), UsbEp0Idle);

	/* Config 75 bytes: 64 + 11, then status OUT. */
	eq("cfg setup", setup(&e, 0x80, 6, 0x0200, 0, 255), 0);
	n = usbep0_in(&e, b, sizeof b);
	eq("cfg first", n, 64);
	n = usbep0_in(&e, b, sizeof b);
	eq("cfg second", n, 11);
	eq("cfg status", usbep0_state(&e), UsbEp0StatusOut);
	eq("cfg zlp", usbep0_out(&e, b, 0), 0);

	/* SET_ADDRESS: status IN ZLP, then DCFG ops. */
	eq("addr setup", setup(&e, 0x00, 5, 5, 0, 0), 0);
	eq("addr state", usbep0_state(&e), UsbEp0StatusIn);
	n = usbep0_in(&e, b, sizeof b);
	eq("addr zlp", n, 0);
	eq("addr idle", usbep0_state(&e), UsbEp0Idle);
	n = usbep0_take_ops(&e, o, 16);
	eq("addr ops", n, 2);
	eq("addr reg", o[0].reg, UsbRegDcfg);
	eq("addr val", o[1].val, 5 << 3);

	/* SET_CONFIGURATION: status IN, then the EP/FIFO ops. */
	eq("cfg2 setup", setup(&e, 0x00, 9, UsbConfigValue, 0, 0), 0);
	usbep0_in(&e, b, sizeof b);
	n = usbep0_take_ops(&e, o, 16);
	eq("ep ops", n, 5);
	eq("ep fifo4", o[0].val, 0x03000c30);

	/* SET_LINE_CODING: OUT 7 bytes, then status IN. */
	memset(b, 0, sizeof b);
	b[1] = 0xc2; b[6] = 8;
	eq("line setup", setup(&e, 0x21, 0x20, 0, 0, 7), 0);
	eq("line state", usbep0_state(&e), UsbEp0DataOut);
	eq("line out", usbep0_out(&e, b, 7), 0);
	eq("line status", usbep0_state(&e), UsbEp0StatusIn);
	eq("line b1", e.g.linecoding[1], 0xc2);
	eq("line zlp", usbep0_in(&e, b, sizeof b), 0);

	/* GET_LINE_CODING: 7 bytes IN, status OUT. */
	eq("getline setup", setup(&e, 0xa1, 0x21, 0, 0, 7), 0);
	n = usbep0_in(&e, b, sizeof b);
	eq("getline len", n, 7);
	eq("getline b1", b[1], 0xc2);
	eq("getline status", usbep0_state(&e), UsbEp0StatusOut);
	usbep0_out(&e, b, 0);

	/* Unknown class request stalls. */
	eq("unknown", setup(&e, 0x21, 0x99, 0, 0, 0), -1);
	eq("unknown state", usbep0_state(&e), UsbEp0Stall);

	if(fails)
		printf("%d usbep0 case(s) FAILED\n", fails);
	else
		printf("all usbep0 cases PASS\n");
	return fails != 0;
}
