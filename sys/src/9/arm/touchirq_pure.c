#include "touchirq.h"

/*
 * Pure sequences from doc/boards/goyave/touch-irq.md:
 *   setup: gpio-eic.c:652 (clock), :170 (DMSK), :183-184 (DIR/INEN),
 *          :411-414 (IS/IBE/IEV level-low), :352 (IC), :360/368 (IE),
 *          then the GIC priority/target/pending/enable.
 *   ack:   IC then IE mask (top half).
 *   rearm: IC then IE unmask (after the packet-end read).
 */

static int
addop(TouchIrqOp *ops, int max, int n, int op, int bank, unsigned off,
	unsigned val)
{
	if(n < 0 || n >= max)
		return -1;
	ops[n].op = op;
	ops[n].bank = bank;
	ops[n].off = off;
	ops[n].val = val;
	return n + 1;
}

int
touchirq_setup_seq(TouchIrqOp *ops, int max)
{
	int n = 0;

	if(ops == 0)
		return -1;
	n = addop(ops, max, n, TouchOpSet, TouchBankAon, 0, 1 << 3);
	n = addop(ops, max, n, TouchOpSet, TouchBankGpio, TouchGpioDmsk,
		TouchGpioBit);
	n = addop(ops, max, n, TouchOpClear, TouchBankGpio, TouchGpioDir,
		TouchGpioBit);
	n = addop(ops, max, n, TouchOpSet, TouchBankGpio, TouchGpioInen,
		TouchGpioBit);
	n = addop(ops, max, n, TouchOpSet, TouchBankGpio, TouchGpioIs,
		TouchGpioBit);
	n = addop(ops, max, n, TouchOpClear, TouchBankGpio, TouchGpioIbe,
		TouchGpioBit);
	n = addop(ops, max, n, TouchOpClear, TouchBankGpio, TouchGpioIev,
		TouchGpioBit);
	n = addop(ops, max, n, TouchOpWrite, TouchBankGpio, TouchGpioIc,
		TouchGpioBit);
	n = addop(ops, max, n, TouchOpSet, TouchBankGpio, TouchGpioIe,
		TouchGpioBit);
	n = addop(ops, max, n, TouchOpWrite, TouchBankGicd,
		TouchGicdIpriority, TouchGicdPriorityVal);
	n = addop(ops, max, n, TouchOpWrite, TouchBankGicd,
		TouchGicdItargets, TouchGicdTargetVal);
	n = addop(ops, max, n, TouchOpWrite, TouchBankGicd,
		TouchGicdIcpendr, TouchGicdBit);
	n = addop(ops, max, n, TouchOpSet, TouchBankGicd,
		TouchGicdIsenabler, TouchGicdBit);
	return n;
}

int
touchirq_ack_seq(TouchIrqOp *ops, int max)
{
	int n = 0;

	if(ops == 0)
		return -1;
	n = addop(ops, max, n, TouchOpWrite, TouchBankGpio, TouchGpioIc,
		TouchGpioBit);
	n = addop(ops, max, n, TouchOpClear, TouchBankGpio, TouchGpioIe,
		TouchGpioBit);
	return n;
}

int
touchirq_rearm_seq(TouchIrqOp *ops, int max)
{
	int n = 0;

	if(ops == 0)
		return -1;
	n = addop(ops, max, n, TouchOpWrite, TouchBankGpio, TouchGpioIc,
		TouchGpioBit);
	n = addop(ops, max, n, TouchOpSet, TouchBankGpio, TouchGpioIe,
		TouchGpioBit);
	return n;
}
