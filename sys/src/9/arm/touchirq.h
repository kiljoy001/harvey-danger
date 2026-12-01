#ifndef HARVEY_TOUCHIRQ_H
#define HARVEY_TOUCHIRQ_H

/*
 * Pure GPIO82 touch-IRQ register sequences, from
 * doc/boards/goyave/touch-irq.md and vendor-sc/gpio-eic.c:
 *   32-50 register map, 170 DMSK, 183-184 DIR/INEN, 352 IC,
 *   360/368 IE, 411-414 level-low (IS=1, IBE=0, IEV=0), 652 clock.
 * GIC: SPI 35 = ID 67; the bank base (GICD) is supplied by the kernel.
 */

enum {
	TouchBankGpio = 0,
	TouchBankAon,
	TouchBankGicd,
};

enum {
	TouchOpSet = 0,		/* read/OR/write */
	TouchOpClear,		/* read/AND ~val/write */
	TouchOpWrite,		/* raw write */
};

/* Group-relative GPIO offsets (pin 82 is group 5, bit 2). */
enum {
	TouchGpioData	= 0x00,
	TouchGpioDmsk	= 0x04,
	TouchGpioDir	= 0x08,
	TouchGpioIs	= 0x0c,
	TouchGpioIbe	= 0x10,
	TouchGpioIev	= 0x14,
	TouchGpioIe	= 0x18,
	TouchGpioRis	= 0x1c,
	TouchGpioMis	= 0x20,
	TouchGpioIc	= 0x24,
	TouchGpioInen	= 0x28,
	TouchGpioBit	= 1 << 2,
};

/* GICD offsets for ID 67: priority 0x400+(67&~3), target 0x800+64,
 * pending 0x280+(67/32)*4, enable 0x100+(67/32)*4, bit 67%32 = 3. */
enum {
	TouchGicdIpriority	= 0x440,
	TouchGicdItargets	= 0x840,
	TouchGicdIcpendr	= 0x288,
	TouchGicdIsenabler	= 0x108,
	TouchGicdBit		= 1 << 3,
	TouchGicdPriorityVal	= 0xa0a0a0a0,
	TouchGicdTargetVal	= 0x01010101,
};

typedef struct TouchIrqOp TouchIrqOp;
struct TouchIrqOp {
	int op;
	int bank;
	unsigned off;
	unsigned val;
};

int	touchirq_setup_seq(TouchIrqOp *, int max);
int	touchirq_ack_seq(TouchIrqOp *, int max);
int	touchirq_rearm_seq(TouchIrqOp *, int max);

#endif
