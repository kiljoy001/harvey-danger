#include "usbenum.h"

/*
 * Endpoint activation mirrors dwc_otg_ep_activate (dwc_otg_cil.c:3268-3292)
 * and the fixed descriptor map in doc/boards/goyave/usb-endpoint-enum.md:
 * FIFO 4/5, notify EP1 IN, bulk EP2 IN, bulk EP2 OUT.  The vendor sets
 * setd0pid for bulk/interrupt and leaves EPEna to the request path.
 */
static int
addop(UsbInitOp *ops, int max, int n, int op, unsigned reg, unsigned val,
	unsigned mask)
{
	if(n < 0 || n >= max)
		return -1;
	ops[n].op = op;
	ops[n].reg = reg;
	ops[n].val = val;
	ops[n].mask = mask;
	return n + 1;
}

int
usbenum_config_ops(UsbGadget *g, UsbInitOp *ops, int max)
{
	unsigned d0 = 1u << 28;	/* DEPCTL.SetD0PID */
	int n = 0, maxpkt;

	if(g == 0 || ops == 0 || !g->configured || max <= 0)
		return -1;
	maxpkt = g->highspeed ? 512 : 64;

	n = addop(ops, max, n, UsbInitWrite, UsbRegDtxfiz4, 0x03000c30, 0);
	n = addop(ops, max, n, UsbInitWrite, UsbRegDtxfiz5, 0x03000f30, 0);
	n = addop(ops, max, n, UsbInitWrite, UsbRegDiepctl1,
		usbgadget_depctl(1, UsbEpInterrupt, 10, 5, 0, 0, 0) | d0, 0);
	n = addop(ops, max, n, UsbInitWrite, UsbRegDiepctl2,
		usbgadget_depctl(1, UsbEpBulk, maxpkt, 4, 0, 0, 0) | d0, 0);
	n = addop(ops, max, n, UsbInitWrite, UsbRegDoepctl2,
		usbgadget_depctl(0, UsbEpBulk, maxpkt, 0, 0, 0, 0) | d0, 0);
	return n;
}
