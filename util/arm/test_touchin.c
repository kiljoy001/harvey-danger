/*
 * Host test for the MIP packet -> input9core In9Event slot protocol.
 * touchin emits raw panel coordinates; input9core's profile owns rotation.
 */
#include <stdio.h>
#include "touch.h"
#include "touchin.h"

static int fails;

static MipEvent
finger(int id, int x, int y, int down)
{
	MipEvent e = { .id = id, .x = x, .y = y, .down = down, .key = -1 };
	return e;
}

static MipEvent
key(int k, int down)
{
	MipEvent e = { .id = -1, .x = 0, .y = 0, .down = down, .key = k };
	return e;
}

static int
same(In9Event *out, int n, In9Event *want, int w)
{
	int i;

	if(n != w){
		printf("FAIL count got %d want %d\n", n, w);
		return 0;
	}
	for(i = 0; i < n; i++)
		if(out[i].type != want[i].type || out[i].code != want[i].code ||
		   out[i].value != want[i].value){
			printf("FAIL event %d got %d/%d/%d want %d/%d/%d\n", i,
				out[i].type, out[i].code, out[i].value,
				want[i].type, want[i].code, want[i].value);
			return 0;
		}
	return 1;
}

static void
case_two_down(void)
{
	MipEvent ev[2] = { finger(0, 10, 20, 1), finger(1, 30, 40, 1) };
	TouchInState st = { 0 };
	In9Event out[16], want[] = {
		{ In9Abs, AbsMtSlot, 0 }, { In9Abs, AbsMtTrackingId, 0 },
		{ In9Abs, AbsMtPositionX, 10 }, { In9Abs, AbsMtPositionY, 20 },
		{ In9Key, BtnTouch, 1 },
		{ In9Abs, AbsMtSlot, 1 }, { In9Abs, AbsMtTrackingId, 1 },
		{ In9Abs, AbsMtPositionX, 30 }, { In9Abs, AbsMtPositionY, 40 },
		{ In9Syn, SynReport, 0 },
	};
	int n = touchin9(ev, 2, out, 16, &st);

	if(!same(out, n, want, 10) || st.active != 3){
		printf("FAIL two-down active %#x\n", st.active);
		fails++;
	}
}

static void
case_later_down(void)
{
	MipEvent a = finger(0, 10, 20, 1), b = finger(1, 30, 40, 1);
	TouchInState st = { 0 };
	In9Event out[16], w1[] = {
		{ In9Abs, AbsMtSlot, 0 }, { In9Abs, AbsMtTrackingId, 0 },
		{ In9Abs, AbsMtPositionX, 10 }, { In9Abs, AbsMtPositionY, 20 },
		{ In9Key, BtnTouch, 1 }, { In9Syn, SynReport, 0 },
	}, w2[] = {
		{ In9Abs, AbsMtSlot, 1 }, { In9Abs, AbsMtTrackingId, 1 },
		{ In9Abs, AbsMtPositionX, 30 }, { In9Abs, AbsMtPositionY, 40 },
		{ In9Syn, SynReport, 0 },
	};
	int n;

	n = touchin9(&a, 1, out, 16, &st);
	if(!same(out, n, w1, 6))
		fails++;
	n = touchin9(&b, 1, out, 16, &st);
	if(!same(out, n, w2, 5))
		fails++;
	if(st.active != 3){
		printf("FAIL later-down active %#x\n", st.active);
		fails++;
	}
}

static void
case_one_of_two_up(void)
{
	MipEvent up = finger(0, 12, 22, 0);
	TouchInState st = { .active = 3 };
	In9Event out[8], want[] = {
		{ In9Abs, AbsMtSlot, 0 }, { In9Abs, AbsMtTrackingId, -1 },
		{ In9Abs, AbsMtPositionX, 12 }, { In9Abs, AbsMtPositionY, 22 },
		{ In9Syn, SynReport, 0 },
	};
	int n = touchin9(&up, 1, out, 8, &st);
	int i;

	if(!same(out, n, want, 5) || st.active != 2){
		printf("FAIL one-up active %#x\n", st.active);
		fails++;
	}
	for(i = 0; i < n; i++)
		if(out[i].type == In9Key && out[i].code == BtnTouch){
			printf("FAIL one-up emitted BTN_TOUCH\n");
			fails++;
		}
}

static void
case_last_up(void)
{
	MipEvent up = finger(1, 32, 42, 0);
	TouchInState st = { .active = 2 };	/* slot 1 */
	In9Event out[8], want[] = {
		{ In9Abs, AbsMtSlot, 1 }, { In9Abs, AbsMtTrackingId, -1 },
		{ In9Abs, AbsMtPositionX, 32 }, { In9Abs, AbsMtPositionY, 42 },
		{ In9Key, BtnTouch, 0 }, { In9Syn, SynReport, 0 },
	};
	int n = touchin9(&up, 1, out, 8, &st);

	if(!same(out, n, want, 6) || st.active != 0){
		printf("FAIL last-up active %#x\n", st.active);
		fails++;
	}
}

static void
case_key_and_touch(void)
{
	MipEvent ev[2] = { key(3, 1), finger(0, 7, 8, 1) };
	TouchInState st = { 0 };
	In9Event out[16], want[] = {
		{ In9Key, 3, 1 },
		{ In9Abs, AbsMtSlot, 0 }, { In9Abs, AbsMtTrackingId, 0 },
		{ In9Abs, AbsMtPositionX, 7 }, { In9Abs, AbsMtPositionY, 8 },
		{ In9Key, BtnTouch, 1 }, { In9Syn, SynReport, 0 },
	};
	int n = touchin9(ev, 2, out, 16, &st);

	if(!same(out, n, want, 7) || st.active != 1){
		printf("FAIL key-touch active %#x\n", st.active);
		fails++;
	}
}

static void
case_short(void)
{
	MipEvent ev = finger(0, 1, 2, 1);
	TouchInState st = { 0 };
	In9Event out[2];

	if(touchin9(&ev, 1, out, 2, &st) >= 0 || st.active != 0){
		printf("FAIL short buffer\n");
		fails++;
	}
}

static void
case_bad_id(void)
{
	MipEvent ev = finger(16, 1, 2, 1);
	TouchInState st = { 0 };
	In9Event out[16];

	if(touchin9(&ev, 1, out, 16, &st) >= 0 || st.active != 0){
		printf("FAIL bad id\n");
		fails++;
	}
}

int
main(void)
{
	case_two_down();
	case_later_down();
	case_one_of_two_up();
	case_last_up();
	case_key_and_touch();
	case_short();
	case_bad_id();
	if(fails){
		printf("%d touchin case(s) FAILED\n", fails);
		return 1;
	}
	printf("all touchin cases PASS\n");
	return 0;
}
