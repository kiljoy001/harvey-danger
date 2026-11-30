/*
 * MIP event -> input9core In9Event.  Pure: no kernel, no libc.  A finger
 * is a five-record MT frame plus SYN; a touchkey is KEY down/up plus SYN.
 * The panel map and the 250 ms hold are input9core's job, not this seam.
 */
#include "touchin.h"

enum {
	TouchFrame = 6,	/* slot, tracking, x, y, BTN_TOUCH, SYN */
	KeyFrame = 2,	/* key, SYN */
};

int
touchin9(MipEvent *e, In9Event *out, int max)
{
	int n;

	if(e == 0 || out == 0)
		return -1;
	n = 0;
	if(e->key >= 0){
		if(max < KeyFrame)
			return -1;
		out[n++] = (In9Event){ In9Key, (unsigned short)e->key,
			e->down ? 1 : 0 };
		out[n++] = (In9Event){ In9Syn, SynReport, 0 };
		return n;
	}
	if(e->id < 0)
		return -1;
	if(max < TouchFrame)
		return -1;
	out[n++] = (In9Event){ In9Abs, AbsMtSlot, e->id };
	out[n++] = (In9Event){ In9Abs, AbsMtTrackingId, e->down ? e->id : -1 };
	out[n++] = (In9Event){ In9Abs, AbsMtPositionX, e->x };
	out[n++] = (In9Event){ In9Abs, AbsMtPositionY, e->y };
	out[n++] = (In9Event){ In9Key, BtnTouch, e->down ? 1 : 0 };
	out[n++] = (In9Event){ In9Syn, SynReport, 0 };
	return n;
}
