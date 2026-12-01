#ifndef HARVEY_USBBRINGUP_H
#define HARVEY_USBBRINGUP_H

/* Stage order from doc/boards/goyave/usb-gadget-bringup.md §2. */
enum {
	UsbStagePower = 0,
	UsbStageCore,
	UsbStageDisconnect,
	UsbStageSetConfig,
	UsbStageEp,
};

/* Returns 5, or -1 if max is too small. */
int	usbbringup_stages(int *, int max);

#endif
