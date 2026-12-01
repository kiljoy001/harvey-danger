#ifndef HARVEY_USBGRX_H
#define HARVEY_USBGRX_H

/*
 * RxFLvl transport for the DWC OTG device path, from
 * doc/boards/goyave/usb-rx-transport.md:
 *   IRQ 87 (vendor-sc/mach/__irqs-sc8830.h:21,28,85), GINTSTS/GINTMSK
 *   rxstsqlvl bit 4 (dwc_otg_regs.h:440,486), GRXSTSP decode
 *   (:522-541), FIFO word reads (dwc_otg_cil.c:4578-4601,3168-3183).
 * Pure: no register access; the kernel runner supplies the popped status
 * word and the FIFO bytes.
 */
#include "usbep0.h"
#include "usbinit.h"

enum {
	UsbGrxGoutNak	= 1,	/* DWC_DSTS_GOUT_NAK, :534 */
	UsbGrxDataUpd	= 2,	/* DWC_STS_DATA_UPDT, :531 */
	UsbGrxXferComp	= 3,	/* DWC_STS_XFER_COMP, :532 */
	UsbGrxSetupComp	= 4,	/* DWC_DSTS_SETUP_COMP, :535 */
	UsbGrxSetupUpd	= 6,	/* DWC_DSTS_SETUP_UPDT, :536 */
};

typedef struct UsbGrxStatus UsbGrxStatus;
struct UsbGrxStatus {
	int	epnum;		/* 3:0 */
	int	bcnt;		/* 14:4 */
	int	dpid;		/* 16:15 */
	int	pktsts;		/* 20:17 */
	int	fn;		/* 24:21 */
};

void	usbgrx_decode(unsigned, UsbGrxStatus *);

/* Bytes the FIFO must yield for this entry (0 = no read, -1 = bad). */
int	usbgrx_nbytes(UsbGrxStatus *);

/* 32-bit FIFO words to read: ceil(nbytes/4). */
int	usbgrx_dwords(UsbGrxStatus *);

/*
 * Deliver one FIFO entry to the EP0 handler.  Returns 1 for a setup,
 * 2 for OUT data, 0 for an ignored entry, -1 for a malformed entry or a
 * stalled control request.
 */
int	usbgrx_packet(UsbEp0 *, UsbGrxStatus *, const unsigned char *, int);

/* GICD writes for ID 87 (SPI 55), same shape as touchirq_pure.c:49-56. */
typedef struct UsbGrxGicOp UsbGrxGicOp;
struct UsbGrxGicOp {
	unsigned	off;
	unsigned	val;
};

int	usbgrx_gic_seq(UsbGrxGicOp *, int max);

/* Handler entry: mask RxFLvl.  Exit: unmask, then clear by write-1. */
int	usbgrx_mask_seq(UsbInitOp *, int max);
int	usbgrx_unmask_seq(UsbInitOp *, int max);

/*
 * USB bus reset, from dwc_otg_pcd_handle_usb_reset_intr
 * (dwc_otg_pcd_intr.c:834-1010): flush FIFOs, arm the EP0 endpoint
 * masks (DAINTMSK inep0/outep0, DOEPMSK setup|xfercompl|ahberr|
 * epdisabled, DIEPMSK xfercompl|timeout|epdisabled|ahberr|intknepmis)
 * and clear DCFG.DevAddr.
 */
int	usbgrx_reset_seq(UsbInitOp *, int max);

#endif
