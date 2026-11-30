#ifndef HARVEY_TOUCHIN_H
#define HARVEY_TOUCHIN_H
#include "touch.h"

/*
 * input9core.h records: type/code/value, Linux evdev numbering.  touchin
 * emits the raw MipEvent x/y; the panel rotation (x = W - ry; y = rx) is
 * input9core's profile, not this seam.
 */
typedef struct In9Event In9Event;
struct In9Event {
	unsigned short type;
	unsigned short code;
	int value;
};

enum {
	In9Syn = 0,
	In9Key = 1,
	In9Abs = 3,

	SynReport = 0,
	AbsMtSlot = 0x2f,
	AbsMtPositionX = 0x35,
	AbsMtPositionY = 0x36,
	AbsMtTrackingId = 0x39,
	BtnTouch = 0x14a,
};

typedef struct TouchInState TouchInState;
struct TouchInState {
	unsigned active;	/* bit n: slot n currently down */
};

int touchin9(MipEvent *ev, int nevent, In9Event *out, int max,
	TouchInState *st);
#endif
