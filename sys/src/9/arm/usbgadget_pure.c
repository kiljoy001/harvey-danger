#include "usbgadget.h"

/*
 * CDC-ACM descriptor bytes, from the vendor g_serial/f_acm:
 *   device:  serial.c:66-81 (patched at :242-272)
 *   config:  f_acm.c:97-202 (FS), :204-242 (HS differences only)
 * The notification endpoint interval is 32 frames at full speed and 4 at
 * high speed (f_acm.c:166-173,204-211); bulk packets are 64/512.
 * bMaxPower 0x32 (100 mA) is a safe default; the vendor derives it from
 * CONFIG_USB_GADGET_VBUS_DRAW, which is not in the export (gap 5).
 */

static int
put(unsigned char *b, int n, int p, int v)
{
	if(p < 0 || p >= n)
		return -1;
	b[p] = (unsigned char)v;
	return p + 1;
}

static int
put16(unsigned char *b, int n, int p, int v)
{
	p = put(b, n, p, v & 0xff);
	if(p < 0)
		return -1;
	return put(b, n, p, (v >> 8) & 0xff);
}

int
usbgadget_device_desc(unsigned char *b, int n, int maxpkt0)
{
	int p = 0;

	if(b == 0 || n < UsbDevDescLen)
		return -1;
	p = put(b, n, p, 18);		/* bLength */
	p = put(b, n, p, 1);		/* DEVICE */
	p = put16(b, n, p, 0x0200);	/* bcdUSB */
	p = put(b, n, p, 0x02);		/* bDeviceClass CDC */
	p = put(b, n, p, 0);		/* subclass */
	p = put(b, n, p, 0);		/* protocol */
	p = put(b, n, p, maxpkt0);	/* bMaxPacketSize0 */
	p = put16(b, n, p, UsbVid);
	p = put16(b, n, p, UsbPid);
	p = put16(b, n, p, 0x2400);	/* bcdDevice */
	p = put(b, n, p, 1);		/* iManufacturer */
	p = put(b, n, p, 2);		/* iProduct */
	p = put(b, n, p, 3);		/* iSerial */
	p = put(b, n, p, 1);		/* bNumConfigurations */
	return p;
}

int
usbgadget_config_desc(unsigned char *b, int n, int highspeed)
{
	int p = 0, maxpkt, interval;

	if(b == 0 || n < UsbConfigDescLen)
		return -1;
	maxpkt = highspeed ? 512 : 64;
	interval = highspeed ? 4 : 32;

	/* Configuration: 2 interfaces, value 2, self-powered, 100 mA. */
	p = put(b, n, p, 9);
	p = put(b, n, p, 2);
	p = put16(b, n, p, UsbConfigDescLen);
	p = put(b, n, p, 2);		/* bNumInterfaces */
	p = put(b, n, p, UsbConfigValue);
	p = put(b, n, p, 0);		/* iConfiguration */
	p = put(b, n, p, 0xc0);		/* self-powered */
	p = put(b, n, p, 0x32);		/* bMaxPower */

	/* Interface Association: control + data. */
	p = put(b, n, p, 8);
	p = put(b, n, p, 0x0b);
	p = put(b, n, p, 0);		/* bFirstInterface */
	p = put(b, n, p, 2);		/* bInterfaceCount */
	p = put(b, n, p, 0x02);		/* class CDC */
	p = put(b, n, p, 0x02);		/* subclass ACM */
	p = put(b, n, p, 0x01);		/* protocol AT */
	p = put(b, n, p, 0);		/* iFunction */

	/* Control interface, 1 endpoint (notify). */
	p = put(b, n, p, 9);
	p = put(b, n, p, 4);
	p = put(b, n, p, 0);		/* bInterfaceNumber */
	p = put(b, n, p, 0);		/* bAlternateSetting */
	p = put(b, n, p, 1);		/* bNumEndpoints */
	p = put(b, n, p, 0x02);
	p = put(b, n, p, 0x02);
	p = put(b, n, p, 0x01);
	p = put(b, n, p, 0);

	/* CDC header, bcdCDC 0x0110. */
	p = put(b, n, p, 5);
	p = put(b, n, p, 0x24);
	p = put(b, n, p, 0x00);
	p = put16(b, n, p, 0x0110);

	/* Call management: no capabilities, data interface 1. */
	p = put(b, n, p, 5);
	p = put(b, n, p, 0x24);
	p = put(b, n, p, 0x01);
	p = put(b, n, p, 0x00);
	p = put(b, n, p, 1);

	/* ACM: line coding/state (USB_CDC_CAP_LINE). */
	p = put(b, n, p, 4);
	p = put(b, n, p, 0x24);
	p = put(b, n, p, 0x02);
	p = put(b, n, p, 0x02);

	/* Union: master 0, slave 1. */
	p = put(b, n, p, 5);
	p = put(b, n, p, 0x24);
	p = put(b, n, p, 0x06);
	p = put(b, n, p, 0);
	p = put(b, n, p, 1);

	/* Notify endpoint, 10 bytes. */
	p = put(b, n, p, 7);
	p = put(b, n, p, 5);
	p = put(b, n, p, UsbEpNotify);
	p = put(b, n, p, 3);		/* interrupt */
	p = put16(b, n, p, 10);
	p = put(b, n, p, interval);

	/* Data interface, 2 bulk endpoints. */
	p = put(b, n, p, 9);
	p = put(b, n, p, 4);
	p = put(b, n, p, 1);		/* bInterfaceNumber */
	p = put(b, n, p, 0);
	p = put(b, n, p, 2);
	p = put(b, n, p, 0x0a);		/* CDC data */
	p = put(b, n, p, 0);
	p = put(b, n, p, 0);
	p = put(b, n, p, 0);

	/* Bulk IN, then bulk OUT. */
	p = put(b, n, p, 7);
	p = put(b, n, p, 5);
	p = put(b, n, p, UsbEpBulkIn);
	p = put(b, n, p, 2);
	p = put16(b, n, p, maxpkt);
	p = put(b, n, p, 0);

	p = put(b, n, p, 7);
	p = put(b, n, p, 5);
	p = put(b, n, p, UsbEpBulkOut);
	p = put(b, n, p, 2);
	p = put16(b, n, p, maxpkt);
	p = put(b, n, p, 0);

	return p;
}
