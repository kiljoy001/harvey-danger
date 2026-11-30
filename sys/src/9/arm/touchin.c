/*
 * MIP packet -> input9core In9Event slot protocol.  Pure: no kernel, no
 * libc, no panel map.  The x/y are the raw panel coordinates from the
 * MipEvent; input9core's profile owns the rotation/scale.
 *
 * Linux slot protocol, one SYN per packet:
 *   new finger: SLOT, TRACKING_ID, X, Y; BTN_TOUCH 1 only when this is the
 *               0 -> 1 finger-count transition;
 *   move:        SLOT, X, Y;
 *   release:     SLOT, TRACKING_ID -1, X, Y; BTN_TOUCH 0 only when this is
 *               the 1 -> 0 transition, after the last TRACKING_ID -1;
 *   key:         KEY code/value.
 * A packet may mix keys and touches; exactly one SYN is appended at the end.
 * The state is committed only if the whole packet fits the output buffer.
 */
#include "touchin.h"

enum {
	SlotMax = MipMaxslot,
};

static int
put(In9Event *out, int max, int n, int type, int code, int value)
{
	if(n >= max)
		return -1;
	out[n].type = type;
	out[n].code = code;
	out[n].value = value;
	return n + 1;
}

int
touchin9(MipEvent *ev, int nevent, In9Event *out, int max,
	TouchInState *st)
{
	TouchInState s;
	int i, n, id;

	if(ev == 0 || out == 0 || st == 0 || nevent < 0)
		return -1;
	s = *st;
	n = 0;
	for(i = 0; i < nevent; i++){
		if(ev[i].key >= 0){
			if(ev[i].key > 0xffff)
				return -1;
			n = put(out, max, n, In9Key, ev[i].key,
				ev[i].down ? 1 : 0);
			if(n < 0)
				return -1;
			continue;
		}
		id = ev[i].id;
		if(id < 0 || id >= SlotMax)
			return -1;
		n = put(out, max, n, In9Abs, AbsMtSlot, id);
		if(n < 0)
			return -1;
		if(ev[i].down){
			if((s.active & (1u << id)) == 0){
				int waszero = s.active == 0;

				n = put(out, max, n, In9Abs, AbsMtTrackingId, id);
				if(n < 0)
					return -1;
				s.active |= 1u << id;
				n = put(out, max, n, In9Abs, AbsMtPositionX,
					ev[i].x);
				if(n < 0)
					return -1;
				n = put(out, max, n, In9Abs, AbsMtPositionY,
					ev[i].y);
				if(n < 0)
					return -1;
				if(waszero){
					n = put(out, max, n, In9Key, BtnTouch, 1);
					if(n < 0)
						return -1;
				}
			}else{
				n = put(out, max, n, In9Abs, AbsMtPositionX,
					ev[i].x);
				if(n < 0)
					return -1;
				n = put(out, max, n, In9Abs, AbsMtPositionY,
					ev[i].y);
				if(n < 0)
					return -1;
			}
		}else{
			int waslast = s.active == (1u << id);

			n = put(out, max, n, In9Abs, AbsMtTrackingId, -1);
			if(n < 0)
				return -1;
			s.active &= ~(1u << id);
			n = put(out, max, n, In9Abs, AbsMtPositionX, ev[i].x);
			if(n < 0)
				return -1;
			n = put(out, max, n, In9Abs, AbsMtPositionY, ev[i].y);
			if(n < 0)
				return -1;
			if(waslast && s.active == 0){
				n = put(out, max, n, In9Key, BtnTouch, 0);
				if(n < 0)
					return -1;
			}
		}
	}
	if(nevent > 0){
		n = put(out, max, n, In9Syn, SynReport, 0);
		if(n < 0)
			return -1;
	}
	*st = s;
	return n;
}
