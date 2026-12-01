#ifndef HARVEY_USBEP0_H
#define HARVEY_USBEP0_H

/*
 * Pure EP0 setup/data/status state machine, from
 * doc/boards/goyave/usb-ep0-handler.md and dwc_otg_pcd_intr.c:
 * setup (8 bytes), data IN/OUT, status IN/OUT, deferred SET_ADDRESS/
 * SET_CONFIGURATION ops, stall.
 */
#include "usbgadget.h"
#include "usbinit.h"

enum {
	UsbEp0Idle = 0,
	UsbEp0DataIn,
	UsbEp0DataOut,
	UsbEp0StatusIn,
	UsbEp0StatusOut,
	UsbEp0Stall,
};

typedef struct UsbEp0 UsbEp0;
struct UsbEp0 {
	UsbGadget g;
	UsbSetup setup;
	int state;
	int maxpkt;
	unsigned char data[128];
	int datalen, dataoff;
	int pending;		/* address/config ops to apply after status */
};

void	usbep0_init(UsbEp0 *, int highspeed);

/* Parse a setup packet and enter the data/status phase.  0, -1 stall. */
int	usbep0_setup(UsbEp0 *, const unsigned char *pkt, int n);

/* Next IN packet (0 = ZLP); -1 on stall. */
int	usbep0_in(UsbEp0 *, unsigned char *buf, int max);

/* Consume OUT data or the status ZLP; -1 on stall. */
int	usbep0_out(UsbEp0 *, const unsigned char *buf, int n);

/* After a completed status: SET_ADDRESS/SET_CONFIGURATION register ops. */
int	usbep0_take_ops(UsbEp0 *, UsbInitOp *, int max);

int	usbep0_state(UsbEp0 *);

#endif
