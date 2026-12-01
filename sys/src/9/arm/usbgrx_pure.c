#include "usbgrx.h"

/*
 * Pure RxFLvl decoder and dispatcher.  Field positions and packet
 * status values are from dwc_otg_regs.h:522-541; the FIFO read sizes
 * are from dwc_otg_cil.c:3168-3183 (SETUP = 2 words) and :4578-4601
 * (data = ceil(bytes/4) words).
 */

void
usbgrx_decode(unsigned d32, UsbGrxStatus *s)
{
	if(s == 0)
		return;
	s->epnum = d32 & 0xf;
	s->bcnt = (d32 >> 4) & 0x7ff;
	s->dpid = (d32 >> 15) & 3;
	s->pktsts = (d32 >> 17) & 0xf;
	s->fn = (d32 >> 21) & 0xf;
}

int
usbgrx_nbytes(UsbGrxStatus *s)
{
	if(s == 0)
		return -1;
	switch(s->pktsts){
	case UsbGrxSetupUpd:
		return s->bcnt == 8 ? 8 : -1;
	case UsbGrxDataUpd:
		return s->bcnt;
	}
	return 0;
}

int
usbgrx_dwords(UsbGrxStatus *s)
{
	int n;

	n = usbgrx_nbytes(s);
	if(n < 0)
		return -1;
	return (n + 3) / 4;
}

int
usbgrx_packet(UsbEp0 *e, UsbGrxStatus *s, const unsigned char *buf, int n)
{
	int nb;

	if(e == 0 || s == 0)
		return -1;
	nb = usbgrx_nbytes(s);
	if(nb < 0)
		return -1;
	if(nb == 0)
		return 0;
	if(s->epnum != 0)	/* bulk endpoints are the next stage */
		return 0;
	if(buf == 0 || n < nb)
		return -1;
	if(s->pktsts == UsbGrxSetupUpd)
		return usbep0_setup(e, buf, nb) == 0 ? 1 : -1;
	return usbep0_out(e, buf, nb) == 0 ? 2 : -1;
}

/*
 * GIC ID 87: priority 0x400+(87&~3), target 0x800+84, clear pending
 * 0x280+(87/32)*4, enable 0x100+(87/32)*4; bit 87%32 = 23.
 */
int
usbgrx_gic_seq(UsbGrxGicOp *ops, int max)
{
	if(ops == 0 || max < 4)
		return -1;
	ops[0].off = 0x454;
	ops[0].val = 0xa0a0a0a0;
	ops[1].off = 0x854;
	ops[1].val = 0x01010101;
	ops[2].off = 0x288;
	ops[2].val = 1u << 23;
	ops[3].off = 0x108;
	ops[3].val = 1u << 23;
	return 4;
}

int
usbgrx_mask_seq(UsbInitOp *ops, int max)
{
	if(ops == 0 || max < 1)
		return -1;
	ops[0].op = UsbInitAnd;
	ops[0].reg = UsbRegGintmsk;
	ops[0].val = UsbGintRxFlvl;
	ops[0].mask = 0;
	return 1;
}

int
usbgrx_unmask_seq(UsbInitOp *ops, int max)
{
	if(ops == 0 || max < 2)
		return -1;
	ops[0].op = UsbInitOr;
	ops[0].reg = UsbRegGintmsk;
	ops[0].val = UsbGintRxFlvl;
	ops[0].mask = 0;
	ops[1].op = UsbInitWrite;
	ops[1].reg = UsbRegGintsts;
	ops[1].val = UsbGintRxFlvl;
	ops[1].mask = 0;
	return 2;
}

/*
 * Bus reset: the vendor flushes both FIFOs and the learning queue,
 * re-arms the EP0 endpoint masks and clears DCFG.DevAddr
 * (dwc_otg_pcd_intr.c:901-1000).  DAINT bits: inep0 = 0, outep0 = 16
 * (dwc_otg_regs.h:1353-1383).  DOEPMSK = xfercompl|epdisabled|ahberr|
 * setup (0x0f); DIEPMSK = xfercompl|epdisabled|ahberr|timeout|
 * intknepmis (0x2f), slave path (:952-1000).
 */
int
usbgrx_reset_seq(UsbInitOp *ops, int max)
{
	int n = 0;

	if(ops == 0 || max < 10)
		return -1;
	ops[n].op = UsbInitWrite;
	ops[n].reg = UsbRegGrstctl;
	ops[n].val = UsbGrstTxAll;
	ops[n++].mask = 0;
	ops[n].op = UsbInitPollZero;
	ops[n].reg = UsbRegGrstctl;
	ops[n].val = 0;
	ops[n++].mask = UsbGrstTxfflsh;
	ops[n].op = UsbInitWrite;
	ops[n].reg = UsbRegGrstctl;
	ops[n].val = UsbGrstRxfflsh;
	ops[n++].mask = 0;
	ops[n].op = UsbInitPollZero;
	ops[n].reg = UsbRegGrstctl;
	ops[n].val = 0;
	ops[n++].mask = UsbGrstRxfflsh;
	ops[n].op = UsbInitWrite;
	ops[n].reg = UsbRegGrstctl;
	ops[n].val = UsbGrstIntknq;
	ops[n++].mask = 0;
	ops[n].op = UsbInitPollZero;
	ops[n].reg = UsbRegGrstctl;
	ops[n].val = 0;
	ops[n++].mask = UsbGrstIntknq;
	ops[n].op = UsbInitWrite;
	ops[n].reg = UsbRegDaintmsk;
	ops[n].val = (1u << 0) | (1u << 16);
	ops[n++].mask = 0;
	ops[n].op = UsbInitWrite;
	ops[n].reg = UsbRegDoepmsk;
	ops[n].val = 0x0f;
	ops[n++].mask = 0;
	ops[n].op = UsbInitWrite;
	ops[n].reg = UsbRegDiepmsk;
	ops[n].val = 0x2f;
	ops[n++].mask = 0;
	ops[n].op = UsbInitAnd;
	ops[n].reg = UsbRegDcfg;
	ops[n].val = 0x3f8;
	ops[n++].mask = 0;
	return n;
}
