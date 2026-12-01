#include <stdio.h>
#include <string.h>
#include "usbgadget.h"

static int fails;

static void
eq(char *what, int got, int want)
{
	if(got != want){
		printf("FAIL %-22s got %d want %d\n", what, got, want);
		fails++;
	}
}

static int
le16(unsigned char *p)
{
	return p[0] | (p[1] << 8);
}

int
main(void)
{
	unsigned char b[128];
	int n;

	/* Device descriptor: serial.c:66-81, patched at :242-272. */
	n = usbgadget_device_desc(b, sizeof b, 64);
	eq("dev len", n, UsbDevDescLen);
	eq("dev bLength", b[0], 18);
	eq("dev type", b[1], 1);
	eq("dev bcdUSB", le16(b + 2), 0x0200);
	eq("dev class", b[4], 0x02);
	eq("dev maxpkt0", b[7], 64);
	eq("dev vid", le16(b + 8), 0x0525);
	eq("dev pid", le16(b + 10), 0xa4a7);
	eq("dev bcdDevice", le16(b + 12), 0x2400);
	eq("dev nconfig", b[17], 1);
	eq("dev n=17", usbgadget_device_desc(b, 17, 64), -1);

	/*
	 * Full-speed configuration: config + IAD + control interface + CDC
	 * header/call/ACM/union + notify EP + data interface + 2 bulk EPs.
	 * f_acm.c:97-202.
	 */
	n = usbgadget_config_desc(b, sizeof b, 0);
	eq("cfg len", n, UsbConfigDescLen);
	eq("cfg bLength", b[0], 9);
	eq("cfg type", b[1], 2);
	eq("cfg wTotalLength", le16(b + 2), UsbConfigDescLen);
	eq("cfg interfaces", b[4], 2);
	eq("cfg value", b[5], UsbConfigValue);
	eq("cfg iConfig", b[6], 0);
	eq("cfg attributes", b[7], 0xc0);
	eq("cfg maxpower", b[8], 0x32);

	/* IAD at 9: f_acm.c:97-108. */
	eq("iad len", b[9], 8);
	eq("iad type", b[10], 0x0b);
	eq("iad first", b[11], 0);
	eq("iad count", b[12], 2);
	eq("iad class", b[13], 0x02);
	eq("iad subclass", b[14], 0x02);
	eq("iad proto", b[15], 0x01);

	/* Control interface at 17, 1 EP (the notify endpoint). */
	eq("ctl len", b[17], 9);
	eq("ctl type", b[18], 4);
	eq("ctl num", b[19], 0);
	eq("ctl neps", b[21], 1);
	eq("ctl class", b[22], 0x02);

	/* CDC functional descriptors at 26, 31, 36, 40. */
	eq("cdc hdr len", b[26], 5);
	eq("cdc hdr type", b[27], 0x24);
	eq("cdc hdr subtype", b[28], 0);
	eq("cdc bcd", le16(b + 29), 0x0110);
	eq("cdc call subtype", b[33], 1);
	eq("cdc acm subtype", b[38], 2);
	eq("cdc acm caps", b[39], 0x02);
	eq("cdc union subtype", b[42], 6);
	eq("cdc union master", b[43], 0);
	eq("cdc union slave", b[44], 1);

	/* Notify endpoint at 45, then the data interface at 52. */
	eq("notify len", b[45], 7);
	eq("notify type", b[46], 5);
	eq("notify addr", b[47], UsbEpNotify);
	eq("notify attr", b[48], 3);
	eq("notify maxpkt", le16(b + 49), 10);
	eq("notify interval", b[51], 32);
	eq("data num", b[54], 1);
	eq("data neps", b[56], 2);
	eq("data class", b[57], 0x0a);

	/* Bulk IN at 61, bulk OUT at 68. */
	eq("bulkin len", b[61], 7);
	eq("bulkin addr", b[63], UsbEpBulkIn);
	eq("bulkin attr", b[64], 2);
	eq("bulkin maxpkt fs", le16(b + 65), 64);
	eq("bulkout addr", b[70], UsbEpBulkOut);
	eq("bulkout maxpkt fs", le16(b + 72), 64);

	/* High speed: 512-byte bulk, notify interval 4 (f_acm.c:204-242). */
	n = usbgadget_config_desc(b, sizeof b, 1);
	eq("hs len", n, UsbConfigDescLen);
	eq("hs notify interval", b[51], 4);
	eq("hs bulkin maxpkt", le16(b + 65), 512);
	eq("hs bulkout maxpkt", le16(b + 72), 512);
	eq("cfg n=74", usbgadget_config_desc(b, 74, 0), -1);

	if(fails)
		printf("%d usbgadget case(s) FAILED\n", fails);
	else
		printf("all usbgadget cases PASS\n");
	return fails != 0;
}
