#include <stdio.h>
#include "usbbringup.h"

int
main(void)
{
	int s[8], n, fails = 0;

	n = usbbringup_stages(s, 8);
	if(n != 5){
		printf("FAIL stage count %d want 5\n", n);
		return 1;
	}
	if(s[0] != UsbStagePower || s[1] != UsbStageCore ||
	   s[2] != UsbStageDisconnect || s[3] != UsbStageSetConfig ||
	   s[4] != UsbStageEp){
		printf("FAIL stage order %d %d %d %d %d\n",
			s[0], s[1], s[2], s[3], s[4]);
		fails++;
	}
	if(usbbringup_stages(s, 4) != -1){
		printf("FAIL small buffer\n");
		fails++;
	}
	if(fails)
		printf("%d usbbringup case(s) FAILED\n", fails);
	else
		printf("all usbbringup cases PASS\n");
	return fails != 0;
}
