#include "usbbringup.h"

int
usbbringup_stages(int *s, int max)
{
	if(s == 0 || max < 5)
		return -1;
	s[0] = UsbStagePower;
	s[1] = UsbStageCore;
	s[2] = UsbStageDisconnect;
	s[3] = UsbStageSetConfig;
	s[4] = UsbStageEp;
	return 5;
}
