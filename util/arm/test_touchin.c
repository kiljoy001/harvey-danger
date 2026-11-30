/*
 * Host test for the MIP -> input9core In9Event mapping.  This is the seam
 * between the kernel's raw packet and input9core; it must not need a kernel.
 */
#include <stdio.h>
#include "touch.h"
#include "touchin.h"

static int fails;

static void
case1(void)
{
	MipEvent e = { .id = 2, .x = 100, .y = 200, .down = 1, .key = -1 };
	In9Event out[8];
	int n, i;
	In9Event want[] = {
		{ In9Abs, AbsMtSlot, 2 },
		{ In9Abs, AbsMtTrackingId, 2 },
		{ In9Abs, AbsMtPositionX, 100 },
		{ In9Abs, AbsMtPositionY, 200 },
		{ In9Key, BtnTouch, 1 },
		{ In9Syn, SynReport, 0 },
	};

	n = touchin9(&e, out, 8);
	if(n != (int)(sizeof want / sizeof want[0])){
		printf("FAIL press count %d\n", n);
		fails++;
		return;
	}
	for(i = 0; i < n; i++)
		if(out[i].type != want[i].type || out[i].code != want[i].code ||
		   out[i].value != want[i].value){
			printf("FAIL press event %d: %d/%d/%d\n", i,
				out[i].type, out[i].code, out[i].value);
			fails++;
		}
}

static void
case2(void)
{
	MipEvent e = { .id = 2, .x = 100, .y = 200, .down = 0, .key = -1 };
	In9Event out[8];
	int n;

	n = touchin9(&e, out, 8);
	if(n != 6 || out[1].code != AbsMtTrackingId ||
	   out[1].value != -1 || out[4].value != 0){
		printf("FAIL release %d\n", n);
		fails++;
	}
}

static void
case3(void)
{
	MipEvent e = { .id = -1, .x = 0, .y = 0, .down = 1, .key = 3 };
	In9Event out[4];
	int n;

	n = touchin9(&e, out, 4);
	if(n != 2 || out[0].type != In9Key || out[0].code != 3 ||
	   out[0].value != 1 || out[1].code != SynReport){
		printf("FAIL key %d\n", n);
		fails++;
	}
}

static void
case4(void)
{
	MipEvent e = { .id = 2, .x = 1, .y = 2, .down = 1, .key = -1 };
	In9Event out[1];

	if(touchin9(&e, out, 1) >= 0){
		printf("FAIL short buffer\n");
		fails++;
	}
}

int
main(void)
{
	case1();
	case2();
	case3();
	case4();
	if(fails){
		printf("%d touchin case(s) FAILED\n", fails);
		return 1;
	}
	printf("all touchin cases PASS\n");
	return 0;
}
