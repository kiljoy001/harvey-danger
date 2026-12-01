/*
 * This file is part of the Harvey operating system. It is subject to the
 * license terms of the GNU GPL v2 in LICENSE.gpl found in the top-level
 * directory of this distribution at http://www.gnu.org/licenses/gpl-2.0.txt
 *
 * ARMv7-A short-descriptor MMU bring-up.
 *
 * The bootstrap kernel runs on an identity map built from 1 MiB sections:
 * RAM is normal write-back memory, everything below it is device memory.
 * That is enough to enter C with caches enabled, and it keeps the kernel's
 * physical and virtual addresses equal so the early boot code can use
 * literal addresses from the linker script.
 */
#include "u.h"
#include "../port/lib.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"
#include "arm.h"

/*
 * Section descriptor bits (ARMv7-A short-descriptor format).  The names
 * follow the ARM ARM: TEX at 14:12, AP[2] at 15, AP[1:0] at 11:10,
 * S at 16, XN at 4, C at 3, B at 2.
 */
enum {
	SecSection	= 2,
	SecB		= 1 << 2,
	SecC		= 1 << 3,
	SecXn		= 1 << 4,
	SecAp2		= 1 << 15,
	SecTexShift	= 12,
	SecS		= 1 << 16,

	/* privileged read/write, no user access */
	ApPrivRW	= 1 << 10,
	/* privileged and user read/write */
	ApFullRW	= 3 << 10,

	/* TEX=001, C=1, B=1: outer and inner write-back, write-allocate */
	AttrNormal	= (1 << SecTexShift) | SecC | SecB | SecS,
	/* TEX=000, C=0, B=1: shareable device, never executed */
	AttrDevice	= SecB | SecXn,
	/* TEX=001, C=0, B=0: normal, outer/inner non-cacheable.  The
	 * panel buffer: the CPU writes it and the LCDC DMA reads it, so
	 * it must not sit in the cache, but Device memory makes the
	 * scroll's small accesses stall the bus. */
	AttrNormalNC	= (1 << SecTexShift) | SecS,
};

u32 arm32l1[4096] __attribute__((aligned(16384)));

static u32
section(u32 pa, u32 attr)
{
	return (pa & 0xfff00000) | ApPrivRW | attr | SecSection;
}

void
arm32mmuinit(void)
{
	int i;
	u32 pa;

	for(i = 0; i < 4096; i++)
		arm32l1[i] = 0;

#ifdef BOARD_GOYAVE
	/* The 1 GiB of DRAM is normal memory; the device windows are
	 * mapped individually (the GIC is below DRAM, uart1 above it). */
	for(pa = PHYSDRAM; pa < DRAMTOP; pa += MiB)
		arm32l1[pa >> 20] = section(pa, AttrNormal);
	arm32l1[((u32)GICD) >> 20] = section(((u32)GICD) & ~(MiB-1), AttrDevice);
	/*
	 * SC8830 physical peripheral windows (__hardware-sc8830.h):
	 *   0x20000000..0x22000000 AHB: USB, SDIO0..2, eMMC, LCDC, AHB, DSI
	 *   0x40000000..0x40500000 AON: ADI/ANA, GPTIMER0, INT, EIC, APTIMER0,
	 *                               SYSCNT, GPIO, PIN, PMU, AONCKG, AONAPB
	 *   0x70000000..0x71800000 APB: UART0..4, I2C0..4, APBCKG, APBREG, INTC0..3
	 * (0xf5...... in the vendor DTS are Linux static SCI_IOMAP VAs.)
	 */
	for(pa = 0x20000000; pa < 0x22000000; pa += MiB)
		arm32l1[pa >> 20] = section(pa, AttrDevice);
	for(pa = 0x40000000; pa < 0x40500000; pa += MiB)
		arm32l1[pa >> 20] = section(pa, AttrDevice);
	for(pa = 0x70000000; pa < 0x71800000; pa += MiB)
		arm32l1[pa >> 20] = section(pa, AttrDevice);
	/*
	 * On-chip IRAM at physical 0.  The sec_debug INFORM magic at 0xf90
	 * (sec_debug.h:47-58) is the reboot-to-download handoff.  kernmap()
	 * does not copy L1[0], so a process still owns 0x0..0xfffff with its
	 * own coarse table and init at 0x20000 keeps working.
	 */
	arm32l1[0] = section(0, AttrDevice);
	/* The inherited framebuffer: normal non-cacheable, so the LCDC
	 * sees every write and the console's copies do not stall. */
	for(pa = FBASE & ~(MiB-1); pa < FBASE + FBH * FBSTRIDE; pa += MiB)
		arm32l1[pa >> 20] = section(pa, AttrNormalNC);
#else
	/* All of RAM below 0x80000000 is normal memory. */
	for(pa = PHYSDRAM; pa < DRAMTOP; pa += MiB)
		arm32l1[pa >> 20] = section(pa, AttrNormal);

	/* Devices (GIC at 0x08000000, PL011 at 0x09000000, ...) below RAM. */
	for(pa = 0; pa < PHYSDRAM; pa += MiB)
		arm32l1[pa >> 20] = section(pa, AttrDevice);
#endif

	/*
	 * The high-vector page lives at 0xffff0000.  There is no RAM there,
	 * so point that section at the first MiB of DRAM (below the image).
	 */
	arm32l1[0xfff] = section(PHYSDRAM, AttrNormal);

	/*
	 * The bootloader may hand us D-cache enabled (the Linux protocol
	 * only promises the MMU off).  The L1 writes above are then still
	 * in the cache, and the table walker after arm32mmuenable() reads
	 * physical memory: clean the table to PoC first or the first fetch
	 * after the switch takes a translation fault.
	 */
	arm32cacheclean(arm32l1, sizeof arm32l1);

	arm32setttbr0((u32)arm32l1);
	arm32setdacr(0x55555555);	/* all domains: client */
	arm32tlbflush();
	arm32cacheflush();
	arm32mmuenable();
}

/*
 * Process address spaces.
 *
 * The kernel keeps its identity-mapped sections; a process gets a copy
 * of them (RAM, the vector page and the two device regions the kernel
 * touches from an interrupt) plus coarse L2 tables for user pages below
 * 0x40000000.  Section entries in the user range are never copied: the
 * user owns everything below USTKTOP except the device windows.
 */
enum {
	L1Entries	= 4096,
	L1Bytes		= L1Entries * 4,
	L2Entries	= 256,
	L2Bytes		= L2Entries * 4,

	/* small page descriptor: bits[1:0] = 0b10, bit0 = XN */
	L2Small		= 2,
	L2Xn		= 1 << 0,
	L2B		= 1 << 2,
	L2C		= 1 << 3,
	L2Tex		= 1 << 6,	/* TEX[2] w/ TEX[1:0]=00: write-allocate */
	L2Share		= 1 << 10,

	ApUser		= 3 << 4,	/* AP[1:0] = 11: user read/write */
	ApUserRo	= 2 << 4,

	L2Normal	= L2Small | L2B | L2C | L2Tex | L2Share,
	L2Device	= L2Small | L2B | L2Xn,
};

static void
kernmap(u32 *l1)
{
	int i;

	for(i = 0; i < L1Entries; i++)
		l1[i] = 0;

	/* The kernel's identity-mapped RAM, above the user range. */
	for(i = PHYSDRAM >> 20; i < (DRAMTOP >> 20); i++)
		l1[i] = arm32l1[i];

	/* The high vector page. */
	l1[0xfff] = arm32l1[0xfff];

	/* Device windows the kernel touches while a process is running. */
	l1[UARTBASE >> 20] = arm32l1[UARTBASE >> 20];
	l1[((u32)GICD) >> 20] = arm32l1[((u32)GICD) >> 20];

#ifdef BOARD_GOYAVE
	/*
	 * The panel console and the SC8830 physical peripheral windows.
	 */
	for(i = (FBASE & ~(MiB-1)) >> 20; i < ((FBASE + FBH * FBSTRIDE + MiB-1) >> 20); i++)
		l1[i] = arm32l1[i];
	for(i = 0x20000000 >> 20; i < 0x22000000 >> 20; i++)
		l1[i] = arm32l1[i];
	for(i = 0x40000000 >> 20; i < 0x40500000 >> 20; i++)
		l1[i] = arm32l1[i];
	for(i = 0x70000000 >> 20; i < 0x71800000 >> 20; i++)
		l1[i] = arm32l1[i];
#endif
}

static u32 *
l1of(Proc *p)
{
	u32 pa, *l1;

	if(p == nil)
		return arm32l1;
	if(p->MMU.mmul1pa == 0){
		pa = physalloc(L1Bytes, nil, nil);
		if(pa == 0)
			panic("mmuput: no memory for a level-1 table");
		l1 = KADDR(pa);
		kernmap(l1);
		arm32cacheclean(l1, L1Bytes);
		p->MMU.mmul1pa = pa;
	}
	return KADDR(p->MMU.mmul1pa);
}

void
mmuput(usize va, Page *page, u32 attr)
{
	Proc *p;
	u32 *l1, *l2, pa, *e, flags;
	u32 size;

	p = externup();
	if(p == nil || page == nil || va >= USTKTOP)
		panic("mmuput: invalid process or address");
	size = PGSZ;
	if((va & (size-1)) || (page->pa & (size-1)))
		panic("mmuput: unaligned mapping");

	l1 = l1of(p);
	e = &l1[va >> 20];
	if((*e & 3) != 1){		/* coarse */
		/* physalloc deals in whole pages; a 1 KiB table uses one. */
		pa = physalloc(PGSZ, nil, nil);
		if(pa == 0)
			panic("mmuput: no memory for a level-2 table");
		memset(KADDR(pa), 0, L2Bytes);
		*e = (pa & ~0x3ff) | 1;
	}
	l2 = KADDR(*e & ~0x3ff);

	flags = L2Normal | ApUser;
	if(!(attr & PTEWRITE))
		flags = L2Normal | ApUserRo;
	if(attr & PTENOEXEC)
		flags |= L2Xn;
	if(attr & PTEUNCACHED)
		flags = L2Device | ApUser;

	l2[(va >> 12) & (L2Entries-1)] = (page->pa & ~(size-1)) | flags;
	/*
	 * The page was filled through the kernel alias (KADDR).  The
	 * Cortex-A7 D-cache is PIPT (Linux cacheid_init sets CACHEID_PIPT
	 * for CTR L1Ip=3, arch/arm/kernel/setup.c:292-320), so one clean to
	 * PoC covers every alias; for an executable PTE the vendor
	 * __sync_icache_dcache does __flush_icache_all as well
	 * (arch/arm/mm/flush.c:230-254).  The kernel tables must also reach
	 * PoC; always flush the TLB.
	 */
	if(!(attr & PTEUNCACHED)){
		/* A7 D-cache is PIPT: the KADDR(pa) clean covers every alias. */
		arm32cacheclean(KADDR(page->pa), PGSZ);
	}
	if(!(attr & PTENOEXEC) && !(attr & PTEUNCACHED))
		arm32cacheflush();
	arm32cacheclean(l2, L2Bytes);
	arm32cacheclean(l1, L1Bytes);
	arm32tlbflush();
#if ARM32DIAG
	if((va & ~(PGSZ-1)) == 0x3f7ff000 || (va & ~(PGSZ-1)) == 0x20000)
		diag("mmuput: up %p l1pa %p va %p pa %p l1e %p l2[%d] %p tlb %p\n",
			p, p->MMU.mmul1pa, va, (u32)page->pa, *e,
			(int)((va >> 12) & (L2Entries-1)),
			l2[(va >> 12) & (L2Entries-1)], arm32ttbr0());
#endif
}

#if ARM32DIAG
u32
arm32ttbr0(void)
{
	u32 v;

	__asm__ volatile("mrc p15, 0, %0, c2, c0, 0" : "=r"(v));
	return v;
}

void
arm32walk(char *tag, u32 va)
{
	Proc *up = externup();
	u32 l1pa, *l1, e, *l2, e2;

	l1pa = arm32ttbr0();
	l1 = KADDR(l1pa);
	e = l1[va >> 20];
	diag("%s: va %p ttbr0 %p l1[%d] %p", tag, va, l1pa,
		(int)(va >> 20), e);
	if((e & 3) == 1){
		l2 = KADDR(e & ~0x3ff);
		e2 = l2[(va >> 12) & (L2Entries-1)];
		diag(" l2[%d] %p", (int)((va >> 12) & (L2Entries-1)), e2);
	}
	diag(" upl1 %p\n", up != nil ? up->MMU.mmul1pa : 0);
}
#endif

void
arm32mmuswitch(u32 l1pa)
{
	u32 tab;

	tab = l1pa != 0 ? l1pa : (u32)arm32l1;
	/* Clean the level-1 table to PoC: every mapping change before a
	 * switch lands here, and the walker reads physical memory. */
	arm32cacheclean((void*)tab, L1Bytes);
	arm32setttbr0(tab);
	arm32tlbflush();
}

void
arm32mmurelease(Proc *p)
{
	u32 *l1, l1pa;
	int i;

	if(p == nil || p->MMU.mmul1pa == 0)
		return;
	l1pa = p->MMU.mmul1pa;
	p->MMU.mmul1pa = 0;
	if(p == externup())
		arm32mmuswitch(0);
	l1 = KADDR(l1pa);
	for(i = 0; i < (USTKTOP >> 20); i++)
		if((l1[i] & 3) == 1)
			physfree(l1[i] & ~0x3ff, PGSZ);
	physfree(l1pa, L1Bytes);
}

/*
 * Install a process's level-1 table, allocating one if exec released it.
 * exec's mmuflush() switches TTBR0 to the kernel table and clears
 * MMU.mmul1pa.  With no other runnable process the scheduler never
 * dispatches again, so the return to user must install the fresh table
 * itself; otherwise every user fetch faults against the kernel map and
 * mmuput() keeps filling a table the CPU is not walking.
 */
void
arm32mmuinstall(Proc *p)
{
	if(p == nil)
		return;
	l1of(p);
	arm32mmuswitch(p->MMU.mmul1pa);
}
