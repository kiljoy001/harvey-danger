#ifndef HARVEY_USBGADGET_H
#define HARVEY_USBGADGET_H

/*
 * CDC-ACM descriptors for the goyave USB console.  Values follow the
 * vendor g_serial/f_acm (linux/drivers/usb/gadget/serial.c:66-81 and
 * f_acm.c:97-242) and the plan in doc/boards/goyave/usb-console.md §7.
 * Pure: no kernel or libc dependency.
 */

enum {
	UsbDevDescLen	= 18,
	UsbConfigDescLen = 75,

	UsbVid		= 0x0525,
	UsbPid		= 0xa4a7,
	UsbConfigValue	= 2,
	UsbEp0Max	= 64,

	UsbEpNotify	= 0x81,
	UsbEpBulkIn	= 0x82,
	UsbEpBulkOut	= 0x02,
};

/* Returns the bytes written (18), or -1 if the buffer is too small. */
int	usbgadget_device_desc(unsigned char *, int, int maxpkt0);

/*
 * Returns the bytes written (75), or -1 if the buffer is too small.
 * highspeed selects 512-byte bulk packets and notify interval 4;
 * full speed uses 64 and 32.  bMaxPower is 0x32 (100 mA); the vendor
 * value depends on CONFIG_USB_GADGET_VBUS_DRAW, which is a gap.
 */
int	usbgadget_config_desc(unsigned char *, int, int highspeed);

/*
 * Control-transfer state machine, from composite.c:1287-1356 (standard
 * device requests), dwc_otg_pcd_intr.c:1714-1732 (SET_ADDRESS) and
 * f_acm.c:340-407 (class requests).  Pure: the caller supplies the setup
 * packet and the data-stage buffer; OUT data arrives in reply[].
 */
enum {
	UsbSetupOk	= 0,
	UsbSetupStall	= -1,
};

enum {
	UsbReqGetStatus		= 0,
	UsbReqClearFeature	= 1,
	UsbReqSetFeature	= 3,
	UsbReqSetAddress	= 5,
	UsbReqGetDescriptor	= 6,
	UsbReqSetDescriptor	= 7,
	UsbReqGetConfiguration	= 8,
	UsbReqSetConfiguration	= 9,
	UsbReqGetInterface	= 10,
	UsbReqSetInterface	= 11,
	UsbReqSetLineCoding	= 0x20,
	UsbReqGetLineCoding	= 0x21,
	UsbReqSetControlLineState = 0x22,
};

typedef struct UsbSetup UsbSetup;
struct UsbSetup {
	int	type;		/* bmRequestType */
	int	request;
	int	value;
	int	index;
	int	length;		/* wLength */
};

typedef struct UsbGadget UsbGadget;
struct UsbGadget {
	int	address;
	int	configured;	/* 0 or UsbConfigValue */
	int	highspeed;
	unsigned char linecoding[7];
	int	dtr;
};

int	usbgadget_setup(UsbGadget *, UsbSetup *, unsigned char *reply,
		int max, int *replylen);

/*
 * Endpoint-control and FIFO encoders, from dwc_otg_regs.h:1529-1621
 * (DEPCTL fields) and :572-580 (FIFO size), with the vendor FIFO plan at
 * dwc_otg_cil.c:1700-1790 and dwc_otg_pcd.c:1424-1480.  SCX35 reserves
 * TX FIFO 1..3 ("first 3 txfifos are 0x40 in shark", dwc_otg_cil.c:1709-1713).
 */
enum {
	UsbEpControl	= 0,
	UsbEpIso	= 1,
	UsbEpBulk	= 2,
	UsbEpInterrupt	= 3,
};

unsigned usbgadget_depctl(int in, int eptype, int maxpkt, int fifo, int ep0,
		int enable, int snak);
unsigned usbgadget_grxfsiz(int rx);
unsigned usbgadget_gnptxfsiz(int rx, int nptx);
unsigned usbgadget_dtxfsiz(int start, int depth);
int	usbgadget_txfifo(int rx, int nptx, int index, int depth, int *start);
int	usbgadget_data_fifo(int n);

/*
 * Console ring buffer and the in-memory fake UDC used by the host tests.
 * The ring drops on full and counts the dropped bytes (usb-console.md §9);
 * the fake runs a full enumeration sequence without hardware.
 */
typedef struct UsbRing UsbRing;
struct UsbRing {
	unsigned char *buf;
	int size;
	int head, tail, used;
	int drop;
};

void	usbring_init(UsbRing *, unsigned char *, int);
int	usbring_put(UsbRing *, const unsigned char *, int);
int	usbring_get(UsbRing *, unsigned char *, int);
int	usbring_used(UsbRing *);

typedef struct UsbFake UsbFake;
struct UsbFake {
	UsbGadget g;
	UsbRing in, out;	/* device -> host, host -> device */
	int configured;
};

void	usbfake_init(UsbFake *, unsigned char *inbuf, int insz,
		unsigned char *outbuf, int outsz);
void	usbfake_reset(UsbFake *);
int	usbfake_control(UsbFake *, UsbSetup *, unsigned char *, int, int *);
int	usbfake_bulk_in(UsbFake *, const unsigned char *, int);
int	usbfake_bulk_out(UsbFake *, unsigned char *, int);
int	usbfake_host_write(UsbFake *, const unsigned char *, int);
int	usbfake_host_read(UsbFake *, unsigned char *, int);

#endif
