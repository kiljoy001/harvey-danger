#include <stdio.h>
#include <string.h>
#include "usbgrx.h"

static int fails;

static void
eq(char *what, int got, int want)
{
	if(got != want){
		printf("FAIL %-22s got %d want %d\n", what, got, want);
		fails++;
	}
}

static unsigned
mk(int epnum, int bcnt, int dpid, int pktsts, int fn)
{
	return epnum | (bcnt << 4) | (dpid << 15) | (pktsts << 17) |
		(fn << 21);
}

static UsbGrxStatus
st(int pktsts, int bcnt)
{
	UsbGrxStatus s;

	s.epnum = 0;
	s.bcnt = bcnt;
	s.dpid = 0;
	s.pktsts = pktsts;
	s.fn = 0;
	return s;
}

int
main(void)
{
	UsbGrxStatus s;
	UsbGrxGicOp g[8];
	UsbInitOp o[16];
	UsbEp0 e;
	unsigned char buf[80], b[64];
	int n, k;

	/* GRXSTSP fields: epnum 3:0, bcnt 14:4, dpid 16:15,
	 * pktsts 20:17, fn 24:21 (dwc_otg_regs.h:522-541). */
	usbgrx_decode(mk(0, 8, 3, 6, 7), &s);
	eq("dec epnum", s.epnum, 0);
	eq("dec bcnt", s.bcnt, 8);
	eq("dec dpid", s.dpid, 3);
	eq("dec pktsts", s.pktsts, 6);
	eq("dec fn", s.fn, 7);
	usbgrx_decode(mk(2, 13, 1, 2, 9), &s);
	eq("dec2 epnum", s.epnum, 2);
	eq("dec2 bcnt", s.bcnt, 13);

	/* FIFO word counts: setup 8 bytes = 2 words; data ceil(bcnt/4). */
	s = st(UsbGrxSetupUpd, 8);
	eq("setup dwords", usbgrx_dwords(&s), 2);
	s = st(UsbGrxDataUpd, 13);
	eq("data 13 dwords", usbgrx_dwords(&s), 4);
	s = st(UsbGrxDataUpd, 64);
	eq("data 64 dwords", usbgrx_dwords(&s), 16);
	s = st(UsbGrxDataUpd, 0);
	eq("data 0 dwords", usbgrx_dwords(&s), 0);
	s = st(UsbGrxSetupComp, 0);
	eq("comp dwords", usbgrx_dwords(&s), 0);
	s = st(UsbGrxXferComp, 0);
	eq("xfer dwords", usbgrx_dwords(&s), 0);

	/* GIC ID 87: prio 0x454, target 0x854, pend 0x288, enable 0x108. */
	n = usbgrx_gic_seq(g, 8);
	eq("gic n", n, 4);
	eq("gic prio off", g[0].off, 0x454);
	eq("gic prio val", g[0].val, 0xa0a0a0a0);
	eq("gic tgt off", g[1].off, 0x854);
	eq("gic tgt val", g[1].val, 0x01010101);
	eq("gic pend off", g[2].off, 0x288);
	eq("gic pend val", g[2].val, 1 << 23);
	eq("gic en off", g[3].off, 0x108);
	eq("gic en val", g[3].val, 1 << 23);

	/* Entry masks RxFLvl; exit unmasks and clears GINTSTS by write-1. */
	n = usbgrx_mask_seq(o, 4);
	eq("mask n", n, 1);
	eq("mask op", o[0].op, UsbInitAnd);
	eq("mask reg", o[0].reg, UsbRegGintmsk);
	eq("mask val", o[0].val, UsbGintRxFlvl);
	n = usbgrx_unmask_seq(o, 4);
	eq("unmask n", n, 2);
	eq("unmask op", o[0].op, UsbInitOr);
	eq("ack op", o[1].op, UsbInitWrite);
	eq("ack reg", o[1].reg, UsbRegGintsts);
	eq("ack val", o[1].val, UsbGintRxFlvl);

	/* Bus reset arms the EP0 endpoint masks and clears DevAddr
	 * (dwc_otg_pcd_intr.c:901-1000). */
	n = usbgrx_reset_seq(o, 16);
	eq("reset n", n, 10);
	eq("reset tx flush", o[0].val, UsbGrstTxAll);
	eq("reset rx flush", o[2].val, UsbGrstRxfflsh);
	eq("reset intknq", o[4].val, UsbGrstIntknq);
	eq("reset daint", o[6].val, 0x00010001);
	eq("reset doepmsk", o[7].val, 0x0f);
	eq("reset diepmsk", o[8].val, 0x2f);
	eq("reset dcfa", o[9].reg, UsbRegDcfg);
	eq("reset dcfg mask", o[9].val, 0x3f8);

	/* SETUP_UPDT feeds usbep0_setup: GET_DESCRIPTOR device. */
	usbep0_init(&e, 1);
	memset(buf, 0, sizeof buf);
	buf[0] = 0x80; buf[1] = 6; buf[3] = 1; buf[6] = 64;
	s = st(UsbGrxSetupUpd, 8);
	eq("setup rc", usbgrx_packet(&e, &s, buf, 8), 1);
	eq("setup state", usbep0_state(&e), UsbEp0DataIn);
	k = usbep0_in(&e, b, sizeof b);
	eq("setup desc len", k, 18);

	/* DATA_UPDT feeds usbep0_out: SET_LINE_CODING, 7 bytes. */
	usbep0_init(&e, 1);
	memset(buf, 0, sizeof buf);
	buf[0] = 0x21; buf[1] = UsbReqSetLineCoding; buf[6] = 7;
	s = st(UsbGrxSetupUpd, 8);
	eq("line setup", usbgrx_packet(&e, &s, buf, 8), 1);
	eq("line state", usbep0_state(&e), UsbEp0DataOut);
	memset(buf, 0, sizeof buf);
	buf[1] = 0xc2; buf[6] = 8;
	s = st(UsbGrxDataUpd, 7);
	eq("line data", usbgrx_packet(&e, &s, buf, 16), 2);
	eq("line state2", usbep0_state(&e), UsbEp0StatusIn);
	eq("line b1", e.g.linecoding[1], 0xc2);

	/* Status-only entries and non-EP0 data are ignored. */
	s = st(UsbGrxSetupComp, 0);
	eq("setup comp", usbgrx_packet(&e, &s, 0, 0), 0);
	s = st(UsbGrxXferComp, 0);
	eq("xfer comp", usbgrx_packet(&e, &s, 0, 0), 0);
	s = st(UsbGrxGoutNak, 0);
	eq("gout nak", usbgrx_packet(&e, &s, 0, 0), 0);
	s = st(UsbGrxDataUpd, 8);
	s.epnum = 2;
	eq("non-ep0", usbgrx_packet(&e, &s, buf, 8), 0);

	/* Malformed SETUP length and a short FIFO read are errors. */
	s = st(UsbGrxSetupUpd, 7);
	eq("setup len bad", usbgrx_packet(&e, &s, buf, 8), -1);
	s = st(UsbGrxDataUpd, 8);
	eq("data short", usbgrx_packet(&e, &s, buf, 4), -1);

	/* Unknown class request: setup stalls through usbep0. */
	usbep0_init(&e, 1);
	memset(buf, 0, sizeof buf);
	buf[0] = 0x21; buf[1] = 0x99;
	s = st(UsbGrxSetupUpd, 8);
	eq("stall rc", usbgrx_packet(&e, &s, buf, 8), -1);
	eq("stall state", usbep0_state(&e), UsbEp0Stall);

	if(fails)
		printf("%d usbgrx case(s) FAILED\n", fails);
	else
		printf("all usbgrx cases PASS\n");
	return fails != 0;
}
