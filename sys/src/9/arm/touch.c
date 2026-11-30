#include "touch.h"

/*
 * MIP 4.0 packet: buf[0] is the info byte.  Bit 7 is the alert flag and
 * the low 7 bits are the total event-data length.  Touch data starts at
 * buf[1] as 6-byte events.  The driver reads 1 + size bytes in one
 * transfer, so the whole packet is present here.
 */
int
mip_parse(const unsigned char *buf, int n, int event_size, MipPacket *p)
{
	int info, size, alert, off, b0, slot, id, key;
	MipEvent *e;

	if(buf == 0 || p == 0 || n < 1)
		return -1;

	info = buf[0];
	size = info & 0x7f;
	alert = info >> 7;
	p->alert = 0;
	p->nevent = 0;

	if(alert){
		if(n < 2 || (buf[1] != 1 && buf[1] != 2))
			return -1;
		p->alert = buf[1];
		return 0;
	}

	if((event_size != 6 && event_size != 8) || size < event_size ||
	   size % event_size != 0 || size + 1 > n ||
	   size / event_size > (int)(sizeof p->ev / sizeof p->ev[0]))
		return -1;

	for(off = 1; off < 1 + size; off += event_size){
		b0 = buf[off];
		e = &p->ev[p->nevent];
		e->id = -1;
		e->key = -1;
		e->down = (b0 & 0x80) != 0;
		e->x = buf[off + 2] | ((buf[off + 1] & 0xf) << 8);
		e->y = buf[off + 3] | ((buf[off + 1] >> 4) << 8);
		if(event_size == 8){
			e->pressure = buf[off + 4];
			e->major = buf[off + 6];
		}else{
			e->major = buf[off + 4];
			e->pressure = buf[off + 5];
		}

		if(b0 & 0x40){		/* screen: finger slot */
			slot = b0 & 0xf;
			id = slot - 1;
			if(id < 0 || id >= MipMaxslot)
				return -1;
			e->id = id;
		}else{			/* touchkey */
			key = b0 & 0xf;
			if(key == 0)
				return -1;
			e->key = key;
		}
		p->nevent++;
	}
	return 0;
}
