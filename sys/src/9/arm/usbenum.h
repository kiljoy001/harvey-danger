#ifndef HARVEY_USBENUM_H
#define HARVEY_USBENUM_H

/*
 * Pure endpoint/FIFO activation for the CDC-ACM gadget, from
 * doc/boards/goyave/usb-endpoint-enum.md:
 *   EP1 IN notify 0x81 (10 bytes, FIFO 5),
 *   EP2 IN bulk 0x82 (64/512, FIFO 4),
 *   EP2 OUT bulk 0x02 (64/512).
 * DEPCTL activation follows dwc_otg_ep_activate (dwc_otg_cil.c:3268-3292):
 * mps/type/txfnum/setd0pid/usbactep, with EPEna left to the request path.
 */
#include "usbinit.h"
#include "usbgadget.h"

enum {
	UsbRegDtxfiz5	= 0x114,	/* 104h + (5-1)*4, dwc_otg_regs.h:146-150 */
	UsbRegDiepctl1	= 0x920,	/* 900h + 0x20*1 */
	UsbRegDiepctl2	= 0x940,	/* 900h + 0x20*2 */
	UsbRegDoepctl2	= 0xb40,	/* b00h + 0x20*2 */
};

/* Fill ops for Configured state.  Returns 5, or -1 if not configured,
 * the buffer is too small, or the gadget is unset. */
int	usbenum_config_ops(UsbGadget *, UsbInitOp *, int max);

/*
 * Next bring-up stages: connect (clear DCTL.SftDiscon, re-arm EP0 OUT)
 * and the per-SETUP register ops (SET_ADDRESS updates DCFG.DevAddr;
 * SET_CONFIGURATION runs the endpoint/FIFO sequence).  Vendor:
 * dwc_otg_cil.c:1967-1978 (SftDiscon), dwc_otg_pcd_intr.c:734-801
 * (EP0 arm), :1714-1732 (SET_ADDRESS), composite.c:629-723 (set_config).
 */
int	usbenum_connect_seq(UsbInitOp *, int max);
int	usbenum_setup_ops(UsbGadget *, UsbSetup *, UsbInitOp *, int max);

#endif
