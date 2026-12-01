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

	/* Setup state machine, usb-console.md 13.1.2. */
	{
		UsbGadget g;
		UsbSetup u;
		unsigned char d[128];

		memset(&g, 0, sizeof g);
		memset(d, 0, sizeof d);

		/* GET_DESCRIPTOR device. */
		u = (UsbSetup){ 0x80, UsbReqGetDescriptor, 0x0100, 0, 64 };
		eq("setup dev rc", usbgadget_setup(&g, &u, d, sizeof d, &n),
			UsbSetupOk);
		eq("setup dev len", n, 18);
		eq("setup dev vid", le16(d + 8), 0x0525);

		/* GET_DESCRIPTOR config. */
		u = (UsbSetup){ 0x80, UsbReqGetDescriptor, 0x0200, 0, 255 };
		eq("setup cfg rc", usbgadget_setup(&g, &u, d, sizeof d, &n),
			UsbSetupOk);
		eq("setup cfg len", n, UsbConfigDescLen);
		eq("setup cfg total", le16(d + 2), UsbConfigDescLen);

		/* String 0 is the language table 0x0409. */
		u = (UsbSetup){ 0x80, UsbReqGetDescriptor, 0x0300, 0, 255 };
		eq("setup str0 rc", usbgadget_setup(&g, &u, d, sizeof d, &n),
			UsbSetupOk);
		eq("setup str0 len", n, 4);
		eq("setup str0 lang", le16(d + 2), 0x0409);

		/* Unknown string index stalls. */
		u = (UsbSetup){ 0x80, UsbReqGetDescriptor, 0x0309, 0, 255 };
		eq("setup str9", usbgadget_setup(&g, &u, d, sizeof d, &n),
			UsbSetupStall);

		/* Short wLength truncates. */
		u = (UsbSetup){ 0x80, UsbReqGetDescriptor, 0x0100, 0, 8 };
		eq("setup short rc", usbgadget_setup(&g, &u, d, sizeof d, &n),
			UsbSetupOk);
		eq("setup short len", n, 8);

		/* Qualifier and other-speed config. */
		u = (UsbSetup){ 0x80, UsbReqGetDescriptor, 0x0600, 0, 255 };
		eq("setup qual rc", usbgadget_setup(&g, &u, d, sizeof d, &n),
			UsbSetupOk);
		eq("setup qual len", n, 10);
		u = (UsbSetup){ 0x80, UsbReqGetDescriptor, 0x0700, 0, 255 };
		eq("setup other rc", usbgadget_setup(&g, &u, d, sizeof d, &n),
			UsbSetupOk);
		eq("setup other len", n, UsbConfigDescLen);

		/* SET_ADDRESS, SET_CONFIGURATION(0/2), bad value. */
		u = (UsbSetup){ 0x00, UsbReqSetAddress, 7, 0, 0 };
		eq("setup addr rc", usbgadget_setup(&g, &u, d, sizeof d, &n),
			UsbSetupOk);
		eq("setup addr", g.address, 7);
		u = (UsbSetup){ 0x00, UsbReqSetConfiguration, 0, 0, 0 };
		eq("setup cfg0 rc", usbgadget_setup(&g, &u, d, sizeof d, &n),
			UsbSetupOk);
		eq("setup cfg0", g.configured, 0);
		u = (UsbSetup){ 0x00, UsbReqSetConfiguration, UsbConfigValue, 0, 0 };
		eq("setup cfg2 rc", usbgadget_setup(&g, &u, d, sizeof d, &n),
			UsbSetupOk);
		eq("setup cfg2", g.configured, UsbConfigValue);
		u = (UsbSetup){ 0x00, UsbReqSetConfiguration, 1, 0, 0 };
		eq("setup cfg bad", usbgadget_setup(&g, &u, d, sizeof d, &n),
			UsbSetupStall);

		/* SET_LINE_CODING: 7 bytes, control interface 0. */
		memset(d, 0, sizeof d);
		d[0] = 0x00; d[1] = 0xc2; d[2] = 0x01; d[3] = 0x00;
		d[4] = 0x00; d[5] = 0x00; d[6] = 0x08;
		u = (UsbSetup){ 0x21, UsbReqSetLineCoding, 0, 0, 7 };
		eq("setup line rc", usbgadget_setup(&g, &u, d, sizeof d, &n),
			UsbSetupOk);
		eq("setup line b0", g.linecoding[0], 0x00);
		eq("setup line b1", g.linecoding[1], 0xc2);
		eq("setup line b6", g.linecoding[6], 0x08);

		/* Wrong length or interface stalls. */
		u = (UsbSetup){ 0x21, UsbReqSetLineCoding, 0, 0, 6 };
		eq("setup line len", usbgadget_setup(&g, &u, d, sizeof d, &n),
			UsbSetupStall);
		u = (UsbSetup){ 0x21, UsbReqSetLineCoding, 0, 1, 7 };
		eq("setup line idx", usbgadget_setup(&g, &u, d, sizeof d, &n),
			UsbSetupStall);

		/* GET_LINE_CODING returns the stored 7 bytes. */
		u = (UsbSetup){ 0xa1, UsbReqGetLineCoding, 0, 0, 7 };
		eq("setup getline rc", usbgadget_setup(&g, &u, d, sizeof d, &n),
			UsbSetupOk);
		eq("setup getline len", n, 7);
		eq("setup getline b1", d[1], 0xc2);

		/* SET_CONTROL_LINE_STATE DTR. */
		u = (UsbSetup){ 0x21, UsbReqSetControlLineState, 3, 0, 0 };
		eq("setup dtr rc", usbgadget_setup(&g, &u, d, sizeof d, &n),
			UsbSetupOk);
		eq("setup dtr", g.dtr & 1, 1);

		/* Unknown class request stalls. */
		u = (UsbSetup){ 0x21, 0x99, 0, 0, 0 };
		eq("setup unknown", usbgadget_setup(&g, &u, d, sizeof d, &n),
			UsbSetupStall);
	}

	/* Endpoint/FIFO encoder, usb-console.md 13.1.3. */
	{
		/* DEPCTL bits: mps 0:10, eptype 18:19, txfnum 22:25,
		 * snak 27, epena 31; usbactep 15 for data EPs. */
		eq("ep0 out arm", usbgadget_depctl(0, UsbEpControl, 64, 0, 1,
			1, 1), 0x88000000);
		eq("bulk in", usbgadget_depctl(1, UsbEpBulk, 64, 4, 0, 1, 0),
			0x81088040);
		eq("bulk out", usbgadget_depctl(0, UsbEpBulk, 64, 0, 0, 1, 1),
			0x88088040);
		eq("notify in", usbgadget_depctl(1, UsbEpInterrupt, 10, 4, 0,
			1, 0), 0x810c800a);

		/* FIFO plan: 800 RX, 16 NP TX, 768 per data TX; FIFO 4 starts
		 * at 800+16+3*768 = 3120. */
		eq("grxfsiz", usbgadget_grxfsiz(800), 800);
		eq("gnptxfsiz", usbgadget_gnptxfsiz(800, 16), 0x00100320);
		eq("dtxfsiz", usbgadget_dtxfsiz(3120, 768), 0x03000c30);
		eq("txfifo start", usbgadget_txfifo(800, 16, 4, 768, &n), 0);
		eq("txfifo value", n, 3120);
		eq("txfifo bad", usbgadget_data_fifo(3), -1);
		eq("txfifo good", usbgadget_data_fifo(4), 4);
	}

	/* Ring buffer and fake UDC, usb-console.md 13.1.4-5. */
	{
		unsigned char rb[8], ib[16], ob[16], x[128];
		UsbRing r;
		UsbFake f;
		UsbSetup u;

		memset(&r, 0, sizeof r);
		usbring_init(&r, rb, sizeof rb);
		eq("ring put 8", usbring_put(&r, (const unsigned char *)"abcdefgh", 8), 8);
		eq("ring used 8", usbring_used(&r), 8);
		eq("ring full put", usbring_put(&r, (const unsigned char *)"ij", 2), 0);
		eq("ring drop", r.drop, 2);
		eq("ring get 5", usbring_get(&r, x, 5), 5);
		eq("ring order", memcmp(x, "abcde", 5), 0);
		eq("ring put 4", usbring_put(&r, (const unsigned char *)"ijkl", 4), 4);
		eq("ring get 7", usbring_get(&r, x, 7), 7);
		eq("ring wrap", memcmp(x, "fghijkl", 7), 0);
		eq("ring empty", usbring_get(&r, x, 1), 0);

		memset(&r, 0, sizeof r);
		eq("ring uninit put", usbring_put(&r, (const unsigned char *)"a", 1), 0);
		eq("ring uninit drop", r.drop, 1);

		/* Fake UDC: reset, descriptors, address, configure, bulk. */
		usbfake_init(&f, ib, sizeof ib, ob, sizeof ob);
		usbfake_reset(&f);
		eq("fake before cfg", usbfake_bulk_in(&f, (const unsigned char *)"a", 1), -1);
		u = (UsbSetup){ 0x80, UsbReqGetDescriptor, 0x0100, 0, 64 };
		eq("fake dev rc", usbfake_control(&f, &u, x, sizeof x, &n),
			UsbSetupOk);
		eq("fake dev len", n, 18);
		u = (UsbSetup){ 0x80, UsbReqGetDescriptor, 0x0200, 0, 255 };
		eq("fake cfg rc", usbfake_control(&f, &u, x, sizeof x, &n),
			UsbSetupOk);
		eq("fake cfg len", n, UsbConfigDescLen);
		u = (UsbSetup){ 0x80, UsbReqGetDescriptor, 0x0300, 0, 255 };
		eq("fake str rc", usbfake_control(&f, &u, x, sizeof x, &n),
			UsbSetupOk);
		eq("fake str len", n, 4);
		u = (UsbSetup){ 0x00, UsbReqSetAddress, 5, 0, 0 };
		eq("fake addr rc", usbfake_control(&f, &u, x, sizeof x, &n),
			UsbSetupOk);
		eq("fake addr", f.g.address, 5);
		u = (UsbSetup){ 0x00, UsbReqSetConfiguration, UsbConfigValue, 0, 0 };
		eq("fake setcfg rc", usbfake_control(&f, &u, x, sizeof x, &n),
			UsbSetupOk);
		eq("fake configured", f.configured, 1);
		eq("fake bulk in", usbfake_bulk_in(&f, (const unsigned char *)"abc", 3), 3);
		eq("fake host read", usbfake_host_read(&f, x, 3), 3);
		eq("fake bulk data", memcmp(x, "abc", 3), 0);
		eq("fake host write", usbfake_host_write(&f, (const unsigned char *)"xyz", 3), 3);
		eq("fake bulk out", usbfake_bulk_out(&f, x, 3), 3);
		eq("fake out data", memcmp(x, "xyz", 3), 0);
	}

	if(fails)
		printf("%d usbgadget case(s) FAILED\n", fails);
	else
		printf("all usbgadget cases PASS\n");
	return fails != 0;
}
