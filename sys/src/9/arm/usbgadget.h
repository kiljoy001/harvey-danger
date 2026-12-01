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

#endif
