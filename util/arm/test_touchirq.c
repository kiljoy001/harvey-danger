#include <stdio.h>
#include "touchirq.h"

static int fails;

static void
op(char *what, TouchIrqOp *o, int i, int kind, int bank, unsigned off,
	unsigned val)
{
	if(o[i].op != kind || o[i].bank != bank || o[i].off != off ||
	   o[i].val != val){
		printf("FAIL %-22s [%d] op %d bank %d off %#x val %#x\n",
			what, i, o[i].op, o[i].bank, o[i].off, o[i].val);
		fails++;
	}
}

int
main(void)
{
	TouchIrqOp o[16];
	int n;

	/* Setup: clock, claim, input, level-low, pending, IE, GIC. */
	n = touchirq_setup_seq(o, 16);
	if(n != 13){
		printf("FAIL %-22s got %d want 13\n", "setup count", n);
		fails++;
	}
	op("clock", o, 0, TouchOpSet, TouchBankAon, 0, 1 << 3);
	op("dmsk", o, 1, TouchOpSet, TouchBankGpio, TouchGpioDmsk,
		TouchGpioBit);
	op("dir", o, 2, TouchOpClear, TouchBankGpio, TouchGpioDir,
		TouchGpioBit);
	op("inen", o, 3, TouchOpSet, TouchBankGpio, TouchGpioInen,
		TouchGpioBit);
	op("is", o, 4, TouchOpSet, TouchBankGpio, TouchGpioIs,
		TouchGpioBit);
	op("ibe", o, 5, TouchOpClear, TouchBankGpio, TouchGpioIbe,
		TouchGpioBit);
	op("iev", o, 6, TouchOpClear, TouchBankGpio, TouchGpioIev,
		TouchGpioBit);
	op("ic", o, 7, TouchOpWrite, TouchBankGpio, TouchGpioIc,
		TouchGpioBit);
	op("ie", o, 8, TouchOpSet, TouchBankGpio, TouchGpioIe,
		TouchGpioBit);
	op("priority", o, 9, TouchOpWrite, TouchBankGicd,
		TouchGicdIpriority, TouchGicdPriorityVal);
	op("target", o, 10, TouchOpWrite, TouchBankGicd,
		TouchGicdItargets, TouchGicdTargetVal);
	op("gic pending", o, 11, TouchOpWrite, TouchBankGicd,
		TouchGicdIcpendr, TouchGicdBit);
	op("gic enable", o, 12, TouchOpSet, TouchBankGicd,
		TouchGicdIsenabler, TouchGicdBit);

	/* Top half: IC then IE mask. */
	n = touchirq_ack_seq(o, 16);
	if(n != 2){
		printf("FAIL %-22s got %d want 2\n", "ack count", n);
		fails++;
	}
	op("ack ic", o, 0, TouchOpWrite, TouchBankGpio, TouchGpioIc,
		TouchGpioBit);
	op("ack ie", o, 1, TouchOpClear, TouchBankGpio, TouchGpioIe,
		TouchGpioBit);

	/* Bottom half after the packet end: IC then IE unmask. */
	n = touchirq_rearm_seq(o, 16);
	if(n != 2){
		printf("FAIL %-22s got %d want 2\n", "rearm count", n);
		fails++;
	}
	op("rearm ic", o, 0, TouchOpWrite, TouchBankGpio, TouchGpioIc,
		TouchGpioBit);
	op("rearm ie", o, 1, TouchOpSet, TouchBankGpio, TouchGpioIe,
		TouchGpioBit);

	if(fails)
		printf("%d touchirq case(s) FAILED\n", fails);
	else
		printf("all touchirq cases PASS\n");
	return fails != 0;
}
