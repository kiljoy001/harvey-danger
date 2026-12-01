#include "usbep0.h"
#include "usbenum.h"

/*
 * EP0 control-transfer state machine.  Vendor phases:
 * setup (dwc_otg_cil.c:3168-3184), dispatch (composite.c:1287-1356),
 * data/status (dwc_otg_pcd_intr.c:1345-1400), deferred SET_ADDRESS
 * (:1714-1732) and SET_CONFIGURATION (composite.c:629-723).
 */

static int
imin(int a, int b)
{
	return a < b ? a : b;
}

static void
zero(void *p, int n)
{
	unsigned char *b = p;
	int i;

	for(i = 0; i < n; i++)
		b[i] = 0;
}

void
usbep0_init(UsbEp0 *e, int highspeed)
{
	zero(e, sizeof *e);
	e->state = UsbEp0Idle;
	e->maxpkt = 64;
	e->g.highspeed = highspeed;
}

int
usbep0_setup(UsbEp0 *e, const unsigned char *pkt, int n)
{
	int rl = 0;

	if(e == 0 || pkt == 0 || n < 8)
		return -1;
	zero(&e->setup, sizeof e->setup);
	e->setup.type = pkt[0];
	e->setup.request = pkt[1];
	e->setup.value = pkt[2] | (pkt[3] << 8);
	e->setup.index = pkt[4] | (pkt[5] << 8);
	e->setup.length = pkt[6] | (pkt[7] << 8);
	e->state = UsbEp0Idle;
	e->datalen = e->dataoff = e->pending = 0;

	/* OUT with a data stage: wait for the data before dispatching. */
	if((e->setup.type & 0x80) == 0 && e->setup.length > 0){
		e->state = UsbEp0DataOut;
		return 0;
	}

	if(usbgadget_setup(&e->g, &e->setup, e->data, sizeof e->data,
	   &rl) != UsbSetupOk){
		e->state = UsbEp0Stall;
		return -1;
	}
	e->datalen = rl;
	e->dataoff = 0;
	if(e->setup.type & 0x80){
		e->state = e->setup.length == 0 ? UsbEp0StatusOut :
			UsbEp0DataIn;
		return 0;
	}
	e->state = UsbEp0StatusIn;
	e->pending = 1;
	return 0;
}

int
usbep0_in(UsbEp0 *e, unsigned char *buf, int max)
{
	int n, i;

	if(e == 0 || buf == 0 || max <= 0)
		return -1;
	if(e->state == UsbEp0Stall)
		return -1;
	if(e->state == UsbEp0DataIn){
		if(e->dataoff >= e->datalen){
			e->state = UsbEp0StatusOut;
			return 0;
		}
		n = imin(e->datalen - e->dataoff, imin(e->maxpkt, max));
		for(i = 0; i < n; i++)
			buf[i] = e->data[e->dataoff + i];
		e->dataoff += n;
		if(e->dataoff >= e->datalen)
			e->state = UsbEp0StatusOut;
		return n;
	}
	if(e->state == UsbEp0StatusIn){
		e->state = UsbEp0Idle;
		return 0;
	}
	return 0;
}

int
usbep0_out(UsbEp0 *e, const unsigned char *buf, int n)
{
	int i, rl = 0;

	if(e == 0)
		return -1;
	if(e->state == UsbEp0Stall)
		return -1;
	if(e->state == UsbEp0DataOut){
		if(n < 0 || e->datalen + n > (int)sizeof e->data)
			return -1;
		for(i = 0; i < n; i++)
			e->data[e->datalen + i] = buf[i];
		e->datalen += n;
		if(e->datalen < e->setup.length)
			return 0;
		if(usbgadget_setup(&e->g, &e->setup, e->data,
		   sizeof e->data, &rl) != UsbSetupOk){
			e->state = UsbEp0Stall;
			return -1;
		}
		e->state = UsbEp0StatusIn;
		e->pending = 1;
		return 0;
	}
	if(e->state == UsbEp0StatusOut){
		if(n != 0)
			return -1;
		e->state = UsbEp0Idle;
		return 0;
	}
	return 0;
}

int
usbep0_take_ops(UsbEp0 *e, UsbInitOp *ops, int max)
{
	int n;

	if(e == 0 || ops == 0 || max <= 0)
		return -1;
	if(e->state != UsbEp0Idle || !e->pending)
		return 0;
	e->pending = 0;
	n = usbenum_setup_ops(&e->g, &e->setup, ops, max);
	return n < 0 ? -1 : n;
}

int
usbep0_state(UsbEp0 *e)
{
	return e == 0 ? UsbEp0Stall : e->state;
}
