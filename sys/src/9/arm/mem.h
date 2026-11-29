/*
 * This file is part of the Harvey operating system. It is subject to the
 * license terms of the GNU GPL v2 in LICENSE.gpl found in the top-level
 * directory of this distribution at http://www.gnu.org/licenses/gpl-2.0.txt
 *
 * ARMv7 memory and machine definitions.  The first target is QEMU's
 * 32-bit "virt" board: RAM at 0x40000000, PL011 at 0x09000000 and a
 * GIC-400 at 0x08000000.
 */
#ifndef HARVEY_ARM_MEM_H
#define HARVEY_ARM_MEM_H

#define KiB	1024u
#define MiB	1048576u
#define GiB	1073741824u

#define PGSZ		(4*KiB)
#define BIGPGSZ		(2*MiB)
#define PGSHIFT		12
#define NPGSZ		2
#define HZ		100
#define KGUARD		(4*KiB)
#define PGROUND(s)	ROUND(s, BY2PG)
#define BY2SE		4
#define BY2WD		4
#define BY2V		8
#define BI2BY		8

#define MAXMACH		4
#define MACHMAX		MAXMACH
#define MACHSIZE	BY2PG
#define L1SIZE		(4*BY2PG)	/* 4096 section entries */

#define KSTACK		(32*KiB)
#define STACKALIGN(sp)	((sp) & ~7)

/*
 * The kernel runs on an identity map: KZERO is the physical base of DRAM,
 * so KADDR/PADDR are no-ops and device registers are reachable at their
 * documented addresses.  User processes get the low 1 GiB.
 */
#ifdef BOARD_GOYAVE
/*
 * Samsung goyave (SM-T113, Spreadtrum SC8830 / SCX30G): DRAM at 0x80000000
 * (1 GiB), bootloader loads the kernel at RAM+0x8000, console UART is
 * uart1 at physical 0x70100000 (Linux maps it to SCI_IOMAP 0xf5362000),
 * GIC-400 at 0x12001000, AON GPTIMER0 at 0x40050000 (GIC SPI 28 = ID 60),
 * and inherited 1024x600 RGB565 framebuffer at 0x9eef4000.
 */
#define PHYSDRAM	0x80000000
#define DRAMTOP		0xc0000000	/* end of the 1 GiB */
#define KSEG0		0x80000000
#define KZERO		KSEG0
#define KTZERO		0x80010000
#else
#define PHYSDRAM	0x40000000
#define DRAMTOP		0x80000000
#define KSEG0		0x40000000
#define KZERO		KSEG0
#define KTZERO		0x40010000
#endif
#define CONFADDR	(KZERO+0x100)
#define MACHADDR	(KZERO+0x2000)
#define L1		(KZERO+0x4000)
#define L2		(KZERO+0x8000)

#define BY2PG		PGSZ
#define PGSHFT		12

/*
 * User address space for 32-bit processes: text starts above the zero
 * page, the stack and the NIX call pages sit just under the kernel's
 * identity-mapped RAM at 0x40000000.
 */
#define UZERO		0
#define UTZERO		(UZERO+BY2PG)
#define UTROUND(x)	PGROUND(x)
#define USTKTOP		PHYSDRAM
#define USTKSIZE	(8*1024*1024)
#define TSTKTOP		(USTKTOP-USTKSIZE)
#define NIXCALL		(TSTKTOP-USTKSIZE)
#define HEAPTOP		(NIXCALL-32*MiB)

#define HVECTORS	0xffff0000

#define BLOCKALIGN	64

#define SEGMAPSIZE	1984
#define SSEGMAPSIZE	16
#define PPN(x)		((x)&~(BY2PG-1))

#define HOWMANY(x, y)	(((x) + (y) - 1) / (y))
#define ROUNDUP(x, y)	(HOWMANY((x), (y)) * (y))
#define ROUNDDN(x, y)	(((x) / (y)) * (y))
#define MIN(a, b)	((a) < (b)? (a): (b))
#define MAX(a, b)	((a) > (b)? (a): (b))
#define ALIGNED(p, a)	(!(((usize)(p)) & ((a) - 1)))
#define BIGPGROUND(x)	ROUNDUP((x), BIGPGSZ)

/*
 * Device map.
 */
#ifdef BOARD_GOYAVE
#define UARTBASE	0x70100000	/* SPRD_UART1_PHYS (uart1) */
#define UARTIRQ		35		/* SCI_IRQ(3) = 32 + 3 */
#define GICD		((u32*)0x12001000)
#define GICC		((u32*)0x12002000)
#define FBASE		0x9eef4000	/* inherited bootloader framebuffer */
#define FBW		1024
#define FBH		600
#define FBSTRIDE	2048		/* bytes per line (RGB565) */
#define TIMERIRQ	60		/* IRQ_AONTMR0_INT: GIC SPI 28 (32+28) */
#else
#define UARTBASE	0x09000000	/* PL011 */
#define UARTIRQ		1
#define GICD		((u32*)0x08000000)
#define GICC		((u32*)0x08010000)
#define FBASE		0
#define TIMERIRQ	27		/* ARM virtual timer PPI */
#endif

#endif
