#include <stdio.h>
#include <string.h>
#include "usbinit.h"

static int fails;

static void
eq(char *what, unsigned got, unsigned want)
{
	if(got != want){
		printf("FAIL %-24s got %#x want %#x\n", what, got, want);
		fails++;
	}
}

static void
op(char *what, UsbInitOp *o, int i, int kind, unsigned reg,
	unsigned val, unsigned mask)
{
	eq(what, (unsigned)o[i].op, (unsigned)kind);
	eq(what, o[i].reg, reg);
	eq(what, o[i].val, val);
	eq(what, o[i].mask, mask);
}

/* Fake DWC register file with a reset/flush that clears after two reads. */
typedef struct Fake Fake;
struct Fake {
	unsigned r[0x1000 / 4];
	int resetleft, rxleft, txleft, intknqleft;
	int stuckreset, stuckflush;
};

static unsigned
frd(void *aux, unsigned off)
{
	Fake *f = aux;

	if(off == UsbRegGrstctl){
		if(f->resetleft > 0 && !f->stuckreset && --f->resetleft == 0)
			f->r[off / 4] &= ~UsbGrstCsftRst;
		if(f->txleft > 0 && !f->stuckflush && --f->txleft == 0)
			f->r[off / 4] &= ~UsbGrstTxfflsh;
		if(f->rxleft > 0 && !f->stuckflush && --f->rxleft == 0)
			f->r[off / 4] &= ~UsbGrstRxfflsh;
		if(f->intknqleft > 0 && !f->stuckflush &&
		   --f->intknqleft == 0)
			f->r[off / 4] &= ~UsbGrstIntknq;
	}
	return f->r[off / 4];
}

static void
fwr(void *aux, unsigned off, unsigned v)
{
	Fake *f = aux;

	f->r[off / 4] = v;
	if(off == UsbRegGrstctl){
		if(v & UsbGrstCsftRst){
			f->r[off / 4] |= UsbGrstCsftRst;
			f->resetleft = 2;
		}
		if(v & UsbGrstTxfflsh){
			f->r[off / 4] |= UsbGrstTxfflsh;
			f->txleft = 2;
		}
		if(v & UsbGrstRxfflsh){
			f->r[off / 4] |= UsbGrstRxfflsh;
			f->rxleft = 2;
		}
		if(v & UsbGrstIntknq){
			f->r[off / 4] |= UsbGrstIntknq;
			f->intknqleft = 2;
		}
	}
}

static void
fdelay(void *aux, unsigned us)
{
	(void)aux;
	(void)us;
}

static void
fakeinit(Fake *f, unsigned snpsid)
{
	memset(f, 0, sizeof *f);
	f->r[UsbRegGsnpsid / 4] = snpsid;
	f->r[UsbRegGrstctl / 4] = UsbGrstAhbIdle;
}

int
main(void)
{
	UsbInitOp o[80];
	UsbInitBus b;
	Fake f;
	int n, i;

	/* Full fixed sequence, default slave/HS/single-FIFO/EP0. */
	n = usbinit_seq(o, 80, 1, 1, 0x4F54294A, 0, 0);
	eq("seq count", n, 38);

	i = 0;
	op("1 gsnpsid", o, i++, UsbInitReadCheck, UsbRegGsnpsid,
		0x4f542000, 0xfffff000);
	op("2 gusbcfg clr", o, i++, UsbInitAnd, UsbRegGusbcfg,
		UsbGusbUlpiSel, 0);
	op("3 gusbcfg phy", o, i++, UsbInitOr, UsbRegGusbcfg,
		UsbGusbPhyIf, 0);
	op("4 grst idle", o, i++, UsbInitPollSet, UsbRegGrstctl,
		0, UsbGrstAhbIdle);
	op("5 grst reset", o, i++, UsbInitWrite, UsbRegGrstctl,
		UsbGrstCsftRst, 0);
	op("6 grst clear", o, i++, UsbInitPollZero, UsbRegGrstctl,
		0, UsbGrstCsftRst);
	op("7 delay", o, i++, UsbInitDelay, 0, 1000, 0);
	op("8 gahbcfg", o, i++, UsbInitWrite, UsbRegGahbcfg, 0, 0);
	op("9 pcgcctl", o, i++, UsbInitWrite, UsbRegPcgcctl, 0, 0);
	op("10 dcfg", o, i++, UsbInitWrite, UsbRegDcfg, 0, 0);
	op("11 grxfsiz", o, i++, UsbInitWrite, UsbRegGrxfsiz, 0x320, 0);
	op("12 gnptxfsiz", o, i++, UsbInitWrite, UsbRegGnptxfsiz,
		0x00100320, 0);
	op("13 dtxfiz4", o, i++, UsbInitWrite, UsbRegDtxfiz4,
		0x03000c30, 0);
	op("14 flush tx", o, i++, UsbInitWrite, UsbRegGrstctl,
		UsbGrstTxAll, 0);
	op("15 flush tx wait", o, i++, UsbInitPollZero, UsbRegGrstctl,
		0, UsbGrstTxfflsh);
	op("16 flush rx", o, i++, UsbInitWrite, UsbRegGrstctl,
		UsbGrstRxfflsh, 0);
	op("17 flush rx wait", o, i++, UsbInitPollZero, UsbRegGrstctl,
		0, UsbGrstRxfflsh);
	op("18 flush nq", o, i++, UsbInitWrite, UsbRegGrstctl,
		UsbGrstIntknq, 0);
	op("19 flush nq wait", o, i++, UsbInitPollZero, UsbRegGrstctl,
		0, UsbGrstIntknq);
	op("20 diepmsk", o, i++, UsbInitWrite, UsbRegDiepmsk, 0, 0);
	op("21 doepmsk", o, i++, UsbInitWrite, UsbRegDoepmsk, 0, 0);
	op("22 daint", o, i++, UsbInitWrite, UsbRegDaint, 0xffffffff, 0);
	op("23 daintmsk", o, i++, UsbInitWrite, UsbRegDaintmsk, 0, 0);
	op("24 diepctl0", o, i++, UsbInitWrite, UsbRegDiepctl0, 0, 0);
	op("25 dieptsiz0", o, i++, UsbInitWrite, UsbRegDieptsiz0, 0, 0);
	op("26 diepdma0", o, i++, UsbInitWrite, UsbRegDiepdma0, 0, 0);
	op("27 diepint0", o, i++, UsbInitWrite, UsbRegDiepint0, 0xff, 0);
	op("28 doepctl0", o, i++, UsbInitWrite, UsbRegDoepctl0, 0, 0);
	op("29 doeptsiz0", o, i++, UsbInitWrite, UsbRegDoeptsiz0, 0, 0);
	op("30 doepdma0", o, i++, UsbInitWrite, UsbRegDoepdma0, 0, 0);
	op("31 doepint0", o, i++, UsbInitWrite, UsbRegDoepint0, 0xff, 0);
	op("32 gintmsk 0", o, i++, UsbInitWrite, UsbRegGintmsk, 0, 0);
	op("33 gintsts", o, i++, UsbInitWrite, UsbRegGintsts,
		0xffffffff, 0);
	op("34 gintmsk dev", o, i++, UsbInitWrite, UsbRegGintmsk,
		UsbGintmskDev, 0);
	op("35 diepmsk under", o, i++, UsbInitOr, UsbRegDiepmsk,
		UsbDiepTxFiFoUnder, 0);
	op("36 dctl sftdiscon", o, i++, UsbInitAnd, UsbRegDctl,
		UsbDctlSftDiscon, 0);
	op("37 ep0 size", o, i++, UsbInitWrite, UsbRegDoeptsiz0,
		UsbDoeptsiz0, 0);
	op("38 ep0 arm", o, i++, UsbInitWrite, UsbRegDoepctl0,
		UsbDoepctl0Arm, 0);
	eq("seq ops checked", i, 38);

	/* DMA/full-speed variant: GAHBCFG and DCFG differ, rxstsqlvl bit
	 * is not set.  The architecture is a runtime gap (GHWCFG2). */
	n = usbinit_seq(o, 80, 0, 0, 0x4F542800, 0, 0);
	eq("dma count", n, 37);	/* no 2.94a DCTL clear */
	eq("dma gahb", o[7].val, UsbGahbIncr4Dma);
	eq("fs dcfg", o[9].val, 1);
	eq("dma gintmsk", o[33].val, 0xd01e3c06);

	/* Data-EP counts come from GHWCFG (runtime); one extra each side
	 * adds the EP1 register block in the vendor loop order. */
	n = usbinit_seq(o, 80, 1, 1, 0x4F54294A, 1, 1);
	eq("ep1 count", n, 46);
	eq("ep1 in ctl", o[27].reg, 0x920);
	eq("ep1 in int", o[30].reg, 0x928);
	eq("ep1 out ctl", o[35].reg, 0xb20);
	eq("ep1 out int", o[38].reg, 0xb28);

	/* Failure paths through the pure executor. */
	b.rd = frd;
	b.wr = fwr;
	b.delay = fdelay;
	b.aux = &f;

	fakeinit(&f, 0x4F54294A);
	n = usbinit_seq(o, 80, 1, 1, 0x4F54294A, 0, 0);
	eq("run ok", usbinit_run(o, n, &b), 0);

	fakeinit(&f, 0x11111111);
	eq("bad snpsid", usbinit_run(o, n, &b), -1);

	fakeinit(&f, 0x4F54294A);
	f.resetleft = 0;
	f.stuckreset = 1;
	eq("reset stuck", usbinit_run(o, n, &b), -1);

	fakeinit(&f, 0x4F54294A);
	f.txleft = 0;
	f.stuckflush = 1;
	eq("flush stuck", usbinit_run(o, n, &b), -1);

	if(fails)
		printf("%d usbinit case(s) FAILED\n", fails);
	else
		printf("all usbinit cases PASS\n");
	return fails != 0;
}
