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

/* ---- control-transfer state machine ------------------------------------ */

static int
copyout(unsigned char *reply, int max, int *replylen,
	const unsigned char *src, int n, int wlen)
{
	int i;

	if(n > wlen)
		n = wlen;
	if(n > max)
		n = max;
	for(i = 0; i < n; i++)
		reply[i] = src[i];
	*replylen = n;
	return UsbSetupOk;
}

int
usbgadget_setup(UsbGadget *g, UsbSetup *u, unsigned char *reply, int max,
	int *replylen)
{
	static const unsigned char lang[4] = { 4, 3, 0x09, 0x04 };
	static const unsigned char harvey[14] = {
		14, 3, 'H', 0, 'a', 0, 'r', 0, 'v', 0, 'e', 0, 'y', 0,
	};
	static const unsigned char qual[10] = {
		10, 6, 0x00, 0x02, 0x02, 0, 0, 64, 1, 0,
	};
	unsigned char tmp[128];
	int n, dtype, index, i;

	if(g == 0 || u == 0 || reply == 0 || replylen == 0)
		return UsbSetupStall;
	*replylen = 0;

	if(u->type == 0x80){		/* standard, device-to-host */
		switch(u->request){
		case UsbReqGetDescriptor:
			dtype = (u->value >> 8) & 0xff;
			index = u->value & 0xff;
			switch(dtype){
			case 1:		/* device */
				n = usbgadget_device_desc(tmp, sizeof tmp,
					UsbEp0Max);
				break;
			case 2:		/* configuration */
				n = usbgadget_config_desc(tmp, sizeof tmp,
					g->highspeed);
				break;
			case 3:		/* string */
				if(index == 0)
					return copyout(reply, max, replylen,
						lang, sizeof lang, u->length);
				if(index <= 3)
					return copyout(reply, max, replylen,
						harvey, sizeof harvey,
						u->length);
				return UsbSetupStall;
			case 6:		/* device qualifier */
				return copyout(reply, max, replylen, qual,
					sizeof qual, u->length);
			case 7:		/* other-speed configuration */
				n = usbgadget_config_desc(tmp, sizeof tmp,
					!g->highspeed);
				break;
			default:
				return UsbSetupStall;
			}
			if(n < 0)
				return UsbSetupStall;
			return copyout(reply, max, replylen, tmp, n,
				u->length);
		case UsbReqGetConfiguration:
			tmp[0] = g->configured ? UsbConfigValue : 0;
			return copyout(reply, max, replylen, tmp, 1,
				u->length);
		case UsbReqGetStatus:
			tmp[0] = tmp[1] = 0;
			return copyout(reply, max, replylen, tmp, 2,
				u->length);
		}
		return UsbSetupStall;
	}

	if(u->type == 0x00){		/* standard, host-to-device */
		switch(u->request){
		case UsbReqSetAddress:
			g->address = u->value & 0x7f;
			return UsbSetupOk;
		case UsbReqSetConfiguration:
			if(u->value != 0 && u->value != UsbConfigValue)
				return UsbSetupStall;
			g->configured = u->value;
			return UsbSetupOk;
		case UsbReqSetFeature:
		case UsbReqClearFeature:
			return UsbSetupOk;
		}
		return UsbSetupStall;
	}

	if(u->type == 0x81 && u->request == UsbReqGetInterface){
		tmp[0] = 0;
		return copyout(reply, max, replylen, tmp, 1, u->length);
	}
	if(u->type == 0x01 && u->request == UsbReqSetInterface){
		if(u->value != 0)
			return UsbSetupStall;
		return UsbSetupOk;
	}

	if(u->type == 0x21){		/* class, host-to-device */
		switch(u->request){
		case UsbReqSetLineCoding:
			if(u->length != 7 || u->index != 0)
				return UsbSetupStall;
			for(i = 0; i < 7; i++)
				g->linecoding[i] = reply[i];
			return UsbSetupOk;
		case UsbReqSetControlLineState:
			g->dtr = u->value & 1;
			return UsbSetupOk;
		}
		return UsbSetupStall;
	}

	if(u->type == 0xa1 && u->request == UsbReqGetLineCoding)
		return copyout(reply, max, replylen, g->linecoding, 7,
			u->length);

	return UsbSetupStall;
}

/* ---- endpoint / FIFO encoders ----------------------------------------- */

unsigned
usbgadget_depctl(int in, int eptype, int maxpkt, int fifo, int ep0,
	int enable, int snak)
{
	unsigned v = 0;

	if(!ep0){
		v |= (unsigned)(maxpkt & 0x7ff);	/* mps 0:10 */
		v |= 1u << 15;				/* usbactep */
	}
	v |= (unsigned)(eptype & 3) << 18;		/* eptype 18:19 */
	if(in)
		v |= (unsigned)(fifo & 0xf) << 22;	/* txfnum 22:25 */
	if(snak)
		v |= 1u << 27;
	if(enable)
		v |= 1u << 31;
	return v;
}

unsigned
usbgadget_grxfsiz(int rx)
{
	return (unsigned)(rx & 0xffff);
}

unsigned
usbgadget_gnptxfsiz(int rx, int nptx)
{
	return ((unsigned)(nptx & 0xffff) << 16) | (unsigned)(rx & 0xffff);
}

unsigned
usbgadget_dtxfsiz(int start, int depth)
{
	return ((unsigned)(depth & 0xffff) << 16) |
		(unsigned)(start & 0xffff);
}

/* First data TX FIFO is 4: FIFO 1..3 are reserved on SCX35. */
int
usbgadget_txfifo(int rx, int nptx, int index, int depth, int *start)
{
	int s, i;

	if(index < 1 || depth <= 0)
		return -1;
	s = rx + nptx;
	for(i = 1; i < index; i++)
		s += depth;
	if(start != 0)
		*start = s;
	return 0;
}

int
usbgadget_data_fifo(int n)
{
	return n >= 4 ? n : -1;
}

/* ---- console ring buffer ----------------------------------------------- */

void
usbring_init(UsbRing *r, unsigned char *buf, int size)
{
	if(r == 0)
		return;
	r->buf = buf;
	r->size = size > 0 ? size : 0;
	r->head = r->tail = r->used = r->drop = 0;
}

int
usbring_put(UsbRing *r, const unsigned char *b, int n)
{
	int i, stored = 0;

	if(r == 0 || b == 0 || n <= 0)
		return 0;
	if(r->buf == 0 || r->size <= 0){
		r->drop += n;
		return 0;
	}
	for(i = 0; i < n; i++){
		if(r->used >= r->size){
			r->drop += n - i;
			break;
		}
		r->buf[r->head] = b[i];
		r->head = (r->head + 1) % r->size;
		r->used++;
		stored++;
	}
	return stored;
}

int
usbring_get(UsbRing *r, unsigned char *b, int n)
{
	int i, got = 0;

	if(r == 0 || b == 0 || n <= 0)
		return 0;
	if(r->buf == 0 || r->size <= 0)
		return 0;
	for(i = 0; i < n; i++){
		if(r->used == 0)
			break;
		b[i] = r->buf[r->tail];
		r->tail = (r->tail + 1) % r->size;
		r->used--;
		got++;
	}
	return got;
}

int
usbring_used(UsbRing *r)
{
	return r == 0 ? 0 : r->used;
}

/* ---- fake UDC ---------------------------------------------------------- */

static void
zerogadget(UsbFake *f)
{
	unsigned char *p = (unsigned char *)&f->g;
	int i;

	for(i = 0; i < (int)sizeof f->g; i++)
		p[i] = 0;
}

void
usbfake_init(UsbFake *f, unsigned char *inbuf, int insz,
	unsigned char *outbuf, int outsz)
{
	zerogadget(f);
	usbring_init(&f->in, inbuf, insz);
	usbring_init(&f->out, outbuf, outsz);
	f->configured = 0;
}

void
usbfake_reset(UsbFake *f)
{
	unsigned char *ib, *ob;
	int is, os;

	ib = f->in.buf;
	is = f->in.size;
	ob = f->out.buf;
	os = f->out.size;
	zerogadget(f);
	usbring_init(&f->in, ib, is);
	usbring_init(&f->out, ob, os);
	f->configured = 0;
}

int
usbfake_control(UsbFake *f, UsbSetup *u, unsigned char *reply, int max,
	int *replylen)
{
	int rc;

	rc = usbgadget_setup(&f->g, u, reply, max, replylen);
	if(rc == UsbSetupOk && u->type == 0x00 &&
	   u->request == UsbReqSetConfiguration)
		f->configured = u->value == UsbConfigValue;
	return rc;
}

int
usbfake_bulk_in(UsbFake *f, const unsigned char *b, int n)
{
	if(f == 0 || !f->configured)
		return -1;
	return usbring_put(&f->in, b, n);
}

int
usbfake_bulk_out(UsbFake *f, unsigned char *b, int n)
{
	if(f == 0 || !f->configured)
		return -1;
	return usbring_get(&f->out, b, n);
}

int
usbfake_host_write(UsbFake *f, const unsigned char *b, int n)
{
	if(f == 0)
		return -1;
	return usbring_put(&f->out, b, n);
}

int
usbfake_host_read(UsbFake *f, unsigned char *b, int n)
{
	if(f == 0)
		return -1;
	return usbring_get(&f->in, b, n);
}
