/*
 * This file is part of the Harvey operating system. It is subject to the
 * license terms of the GNU GPL v2 in LICENSE.gpl found in the top-level
 * directory of this distribution at http://www.gnu.org/licenses/gpl-2.0.txt
 *
 * ARMv7-A primitives: PL011 console, delays and cache maintenance.
 */
#include "u.h"
#include "mem.h"
#include "arm.h"

#ifdef BOARD_GOYAVE
/*
 * Spreadtrum UART (uart1, the bootloader's console).  Register layout
 * from drivers/tty/serial/serial_sprd.c in the vendor tree: TXD 0x00,
 * RXD 0x04, STS0 0x08, STS1 0x0c.  STS0 bit 1 is TX FIFO empty; the
 * low byte of STS1 is the RX FIFO count.  The bootloader already set
 * the baud/gate, so the bring-up only needs a bounded poll and a write.
 */
enum {
	SprdTxd		= 0x00,
	SprdRxd		= 0x04,
	SprdSts0	= 0x08,
	SprdSts1	= 0x0c,

	SprdTxEmpty	= 1 << 1,
	SprdPoll	= 2000,	/* do not stall the console on a dead UART */
};

#define UARTREG(r)	(*(volatile u32*)(UARTBASE + (r)))

extern void fbinit(void);
extern void fbputc(int);

void
uartinit(void)
{
	fbinit();
}

void
uartputc(int c)
{
	int i;

	fbputc(c);
	for(i = 0; i < SprdPoll && !(UARTREG(SprdSts0) & SprdTxEmpty); i++)
		;
	UARTREG(SprdTxd) = c;
}

int
uartgetc(void)
{
	if(!(UARTREG(SprdSts1) & 0xff))
		return -1;
	return UARTREG(SprdRxd);
}
#else
enum {
	Uartdr		= 0x00,
	Uartfr		= 0x18,
	Uartibrd	= 0x24,
	Uartfbrd	= 0x28,
	Uartlcrh	= 0x2c,
	Uartcr		= 0x30,
	Uarticr		= 0x44,

	Uarttxff	= 1 << 5,
	Uartrxfe	= 1 << 4,
	Uartfen		= 1 << 4,
	Uartwlen8	= 3 << 5,
	Uartuen		= 1 << 0,
	Uarttxe		= 1 << 8,
	Uartrxe		= 1 << 9,
};

#define UARTREG(r)	(*(volatile u32*)(UARTBASE + (r)))

void
uartinit(void)
{
	UARTREG(Uartcr) = 0;
	UARTREG(Uarticr) = 0x7ff;
	/* QEMU ignores the divisor; keep the usual 24 MHz / 115200 values. */
	UARTREG(Uartibrd) = 13;
	UARTREG(Uartfbrd) = 1;
	UARTREG(Uartlcrh) = Uartfen | Uartwlen8;
	UARTREG(Uartcr) = Uartuen | Uarttxe | Uartrxe;
}

void
uartputc(int c)
{
	while(UARTREG(Uartfr) & Uarttxff)
		;
	UARTREG(Uartdr) = c;
}

int
uartgetc(void)
{
	if(UARTREG(Uartfr) & Uartrxfe)
		return -1;
	return UARTREG(Uartdr);
}
#endif /* BOARD_GOYAVE */

void
putstr(char *s)
{
	while(*s)
		uartputc(*s++);
}


/*
 * The kernel's print() (port/print.c) formats into a buffer and hands it
 * to the console layer through consuartputs.  Route that at the PL011.
 */
void
arm32conswrite(char *s, int n)
{
	while(n-- > 0)
		uartputc(*s++);
}
