#include "usbinit.h"

/*
 * Pure device-mode core-init sequence, doc/boards/goyave/usb-core-init.md
 * rows 1-11.  Vendor order: dwc_otg_core_init() then
 * dwc_otg_core_dev_init() (dwc_otg_cil.c:1235-1265,1646-1978), with the
 * EP0 arm from dwc_otg_pcd_intr.c:734-801.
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
usbinit_seq(UsbInitOp *ops, int max, int highspeed, int slave,
	unsigned snpsid, int nin, int nout)
{
	unsigned gahb, gintmsk;
	int n = 0, i;

	if(ops == 0 || nin < 0 || nout < 0)
		return -1;

	/* 1: GSNPSID, dwc_otg_driver.c:830-843. */
	n = addop(ops, max, n, UsbInitReadCheck, UsbRegGsnpsid,
		0x4f542000, 0xfffff000);
	/* 2: GUSBCFG UTMI/16-bit, dwc_otg_cil.c:1349-1363. */
	n = addop(ops, max, n, UsbInitAnd, UsbRegGusbcfg, UsbGusbUlpiSel, 0);
	n = addop(ops, max, n, UsbInitOr, UsbRegGusbcfg, UsbGusbPhyIf, 0);
	/* 3: core reset, dwc_otg_cil.c:5011-5054. */
	n = addop(ops, max, n, UsbInitPollSet, UsbRegGrstctl, 0,
		UsbGrstAhbIdle);
	n = addop(ops, max, n, UsbInitWrite, UsbRegGrstctl,
		UsbGrstCsftRst, 0);
	n = addop(ops, max, n, UsbInitPollZero, UsbRegGrstctl, 0,
		UsbGrstCsftRst);
	n = addop(ops, max, n, UsbInitDelay, 0, 1000, 0);
	/* 4: GAHBCFG; GHWCFG2 selects the branch (runtime gap). */
	gahb = slave ? 0 : UsbGahbIncr4Dma;
	n = addop(ops, max, n, UsbInitWrite, UsbRegGahbcfg, gahb, 0);
	/* 5: PCGCCTL = 0, dwc_otg_cil.c:1662-1663. */
	n = addop(ops, max, n, UsbInitWrite, UsbRegPcgcctl, 0, 0);
	/* 6: DCFG.DevSpd/PerFrInt, dwc_otg_cil.c:1124-1150,1666-1681. */
	n = addop(ops, max, n, UsbInitWrite, UsbRegDcfg, highspeed ? 0 : 1, 0);
	/* 7: FIFOs, dwc_otg_cil.c:1700-1790; driver defaults 800/16/768. */
	n = addop(ops, max, n, UsbInitWrite, UsbRegGrxfsiz, 0x320, 0);
	n = addop(ops, max, n, UsbInitWrite, UsbRegGnptxfsiz, 0x00100320, 0);
	n = addop(ops, max, n, UsbInitWrite, UsbRegDtxfiz4, 0x03000c30, 0);
	/* 8: flush TX all, RX, learning queue, dwc_otg_cil.c:1816-1825. */
	n = addop(ops, max, n, UsbInitWrite, UsbRegGrstctl, UsbGrstTxAll, 0);
	n = addop(ops, max, n, UsbInitPollZero, UsbRegGrstctl, 0,
		UsbGrstTxfflsh);
	n = addop(ops, max, n, UsbInitWrite, UsbRegGrstctl, UsbGrstRxfflsh, 0);
	n = addop(ops, max, n, UsbInitPollZero, UsbRegGrstctl, 0,
		UsbGrstRxfflsh);
	n = addop(ops, max, n, UsbInitWrite, UsbRegGrstctl, UsbGrstIntknq, 0);
	n = addop(ops, max, n, UsbInitPollZero, UsbRegGrstctl, 0,
		UsbGrstIntknq);
	/* 9: masks and EP clear, dwc_otg_cil.c:1834-1900.  The EP count is
	 * runtime (GHWCFG); nin/nout carry it, 0 = EP0 only. */
	n = addop(ops, max, n, UsbInitWrite, UsbRegDiepmsk, 0, 0);
	n = addop(ops, max, n, UsbInitWrite, UsbRegDoepmsk, 0, 0);
	n = addop(ops, max, n, UsbInitWrite, UsbRegDaint, 0xffffffff, 0);
	n = addop(ops, max, n, UsbInitWrite, UsbRegDaintmsk, 0, 0);
	for(i = 0; i <= nin; i++){
		n = addop(ops, max, n, UsbInitWrite, 0x900 + 0x20 * i, 0, 0);
		n = addop(ops, max, n, UsbInitWrite, 0x910 + 0x20 * i, 0, 0);
		n = addop(ops, max, n, UsbInitWrite, 0x914 + 0x20 * i, 0, 0);
		n = addop(ops, max, n, UsbInitWrite, 0x908 + 0x20 * i, 0xff, 0);
	}
	for(i = 0; i <= nout; i++){
		n = addop(ops, max, n, UsbInitWrite, 0xb00 + 0x20 * i, 0, 0);
		n = addop(ops, max, n, UsbInitWrite, 0xb10 + 0x20 * i, 0, 0);
		n = addop(ops, max, n, UsbInitWrite, 0xb14 + 0x20 * i, 0, 0);
		n = addop(ops, max, n, UsbInitWrite, 0xb08 + 0x20 * i, 0xff, 0);
	}
	/* 10: interrupts, dwc_otg_cil.c:1908-1978.  The mask is the
	 * slave/single-FIFO/non-multiproc case; other branches are runtime
	 * gaps (GHWCFG/DMA). */
	gintmsk = slave ? UsbGintmskDev : (UsbGintmskDev & ~(1 << 4));
	n = addop(ops, max, n, UsbInitWrite, UsbRegGintmsk, 0, 0);
	n = addop(ops, max, n, UsbInitWrite, UsbRegGintsts, 0xffffffff, 0);
	n = addop(ops, max, n, UsbInitWrite, UsbRegGintmsk, gintmsk, 0);
	n = addop(ops, max, n, UsbInitOr, UsbRegDiepmsk,
		UsbDiepTxFiFoUnder, 0);
	if(snpsid >= 0x4F54294A)
		n = addop(ops, max, n, UsbInitAnd, UsbRegDctl,
			UsbDctlSftDiscon, 0);
	/* 11: EP0 OUT arm, dwc_otg_pcd_intr.c:734-801. */
	n = addop(ops, max, n, UsbInitWrite, UsbRegDoeptsiz0,
		UsbDoeptsiz0, 0);
	n = addop(ops, max, n, UsbInitWrite, UsbRegDoepctl0,
		UsbDoepctl0Arm, 0);
	return n;
}

int
usbinit_run(UsbInitOp *ops, int n, UsbInitBus *bus)
{
	unsigned v;
	int i, k;

	if(ops == 0 || bus == 0 || bus->rd == 0 || bus->wr == 0 || n < 0)
		return -1;
	for(i = 0; i < n; i++){
		switch(ops[i].op){
		case UsbInitReadCheck:
			v = bus->rd(bus->aux, ops[i].reg);
			if((v & ops[i].mask) != ops[i].val)
				return -1;
			break;
		case UsbInitWrite:
			bus->wr(bus->aux, ops[i].reg, ops[i].val);
			break;
		case UsbInitOr:
			v = bus->rd(bus->aux, ops[i].reg);
			bus->wr(bus->aux, ops[i].reg, v | ops[i].val);
			break;
		case UsbInitAnd:
			v = bus->rd(bus->aux, ops[i].reg);
			bus->wr(bus->aux, ops[i].reg, v & ~ops[i].val);
			break;
		case UsbInitPollSet:
			for(k = 0; k < 10000; k++){
				v = bus->rd(bus->aux, ops[i].reg);
				if((v & ops[i].mask) == ops[i].mask)
					break;
				if(bus->delay != 0)
					bus->delay(bus->aux, 1);
			}
			if(k == 10000)
				return -1;
			break;
		case UsbInitPollZero:
			for(k = 0; k < 10000; k++){
				v = bus->rd(bus->aux, ops[i].reg);
				if((v & ops[i].mask) == 0)
					break;
				if(bus->delay != 0)
					bus->delay(bus->aux, 1);
			}
			if(k == 10000)
				return -1;
			break;
		case UsbInitDelay:
			if(bus->delay != 0)
				bus->delay(bus->aux, ops[i].val);
			break;
		default:
			return -1;
		}
	}
	return 0;
}
