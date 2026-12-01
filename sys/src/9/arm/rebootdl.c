/*
 * Reboot-to-download (Samsung Odin) for goyave.
 *
 * The vendor sequence and every register are in
 * doc/boards/goyave/reboot-download.md.  Short form, from
 * linux/arch/arm/mach-sc/sec-reboot.c and watchdog.c:
 *
 *   SPRD_INFORM2 = 0x12345678        ("don't enter lpm mode")
 *   SPRD_INFORM3 = 0x12345670 | 1    (prefix | download)
 *   ANA_RST_STATUS = 0x40            (set_reboot_mode("download") -> normal)
 *   arm the chip watchdog and do not kick it -> SoC reset -> bootloader
 *   reads INFORM3 and enters download.
 *
 * INFORM3 is in the on-chip IRAM at physical 0xf90 (SPRD_IRAM0_PHYS 0,
 * sec_debug.h:47-58).  The kernel L1 maps the first MiB as a device for
 * this path; kernmap() does not copy L1[0], so a process still gets its
 * own coarse table at 0x20000.  The write therefore runs with TTBR0 on
 * the kernel table (arm32mmuswitch(0)).
 *
 * The watchdog and ANA GLB registers are 16-bit ADI/ANA registers; the
 * vendor writes them with a 32-bit store of the 16-bit value
 * (adi.c:244-266) and reads with the ADI read command (adi.c:163-192).
 */
#include "u.h"
#include "../port/lib.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"
#include "rebootdl.h"

enum {
	Inform2		= 0x0f8c,	/* SPRD_INFORM2, sec_debug.h:47-58 */
	Inform3		= 0x0f90,	/* SPRD_INFORM3 */

	AonApbEb0	= 0x402e0000,	/* __hardware-sc8830.h:278 */
	AdiEb		= 1 << 16,	/* __regs_aon_apb.h:88 */
	AdiBase		= 0x40030000,	/* __hardware-sc8830.h:474 */
	AdiRdCmd	= 0x024,	/* adi.c:47-53 */
	AdiRdData	= 0x028,
	AdiReadBusy	= 1u << 31,

	AnaGlb		= 0x40038800,	/* ANA_CTL_GLB_BASE, __hardware-sc8830.h:545 */
	AnaAgen		= AnaGlb + 0x000,	/* __regs_ana_glb.h:29 */
	AnaRtcClkEn	= AnaGlb + 0x008,	/* __regs_ana_glb.h:31 */
	AnaRstStatus	= AnaGlb + 0x0e8,	/* __regs_ana_glb.h:87 */
	AnaWdgEn	= 1 << 2,	/* BIT_ANA_WDG_EN, __regs_ana_glb.h:126 */
	AnaRtcWdgEn	= 1 << 2,	/* BIT_RTC_WDG_EN, __regs_ana_glb.h:148 */
	HwrstNormal	= 0x40,		/* watchdog.h:219 */

	Wdg		= 0x40038040,	/* ANA_WDG_BASE, __hardware-sc8830.h:532 */
	WdgLoadLow	= 0x00,		/* watchdog.h:96-110 */
	WdgLoadHigh	= 0x04,
	WdgCtrl		= 0x08,
	WdgIntRaw	= 0x10,
	WdgLock		= 0x20,

	WdgCntEn	= 1 << 1,	/* watchdog.h:112-114 */
	WdgNewVer	= 1 << 2,
	WdgRstEn	= 1 << 3,
	WdgLdBsy	= 1 << 4,

	HangMs		= 15000,	/* 15 s; kicked once a second */
};

int arm32rebootready;

static int rebootdl_armed;
static int rebootdl_ticks;
static unsigned rebootdl_hangcnt;

static u32
mmrd(u32 a)
{
	return *(volatile u32*)a;
}

static void
mmwr(u32 a, u32 v)
{
	*(volatile u32*)a = v;
}

/* adi.c:163-192: write the address, wait for RD_DATA[31] to clear. */
static int
adird(u32 pa, u32 *vp)
{
	u32 v;
	int i;

	mmwr(AdiBase + AdiRdCmd, pa);
	for(i = 0; i < 2000; i++){
		v = mmrd(AdiBase + AdiRdData);
		if((v & AdiReadBusy) == 0){
			*vp = v & 0xffff;
			return 0;
		}
		microdelay(1);
	}
	return -1;
}

/* adi.c:244-266: a 32-bit store of the 16-bit value. */
static void
adiwr(u32 pa, u32 v)
{
	mmwr(pa, v & 0xffff);
}

/* adi.c:282-296: read, modify, write. */
static int
adiset(u32 pa, u32 bits)
{
	u32 v;

	if(adird(pa, &v) < 0)
		return -1;
	adiwr(pa, v | bits);
	return 0;
}

/*
 * watchdog.c:55-70, the chip watchdog (not the DT sprd,watchdog node):
 * enable the interface and work clocks, unlock, NEW_VER, load, then
 * CNT_EN|RST_EN, then lock.  The counter is not kicked afterwards.
 */
static int
rebootdl_wdgarm(unsigned cnt)
{
	u32 v;
	int i;

	if(adiset(AnaAgen, AnaWdgEn) < 0)
		return -1;
	if(adiset(AnaRtcClkEn, AnaRtcWdgEn) < 0)
		return -1;
	adiwr(Wdg + WdgLock, RebootWdgKey);
	if(adiset(Wdg + WdgCtrl, WdgNewVer) < 0)
		return -1;
	adiwr(Wdg + WdgLoadHigh, (cnt >> 16) & 0xffff);
	adiwr(Wdg + WdgLoadLow, cnt & 0xffff);
	for(i = 0; i < 10000; i++){
		if(adird(Wdg + WdgIntRaw, &v) == 0 && (v & WdgLdBsy) == 0)
			break;
		microdelay(1);
	}
	if(adiset(Wdg + WdgCtrl, WdgCntEn | WdgRstEn) < 0)
		return -1;
	adiwr(Wdg + WdgLock, (u16)~RebootWdgKey);
	return 0;
}

/* The kernel has the IRAM section; a process does not. */
static void
rebootdl_kernelmap(void)
{
	arm32mmuswitch(0);
}

/*
 * Called once after the MMU and the AON window are up.  Enabling the ADI
 * clock is the same write the touch/ADI code does (adi.c:351).
 */
void
arm32rebootinit(void)
{
	mmwr(AonApbEb0, mmrd(AonApbEb0) | AdiEb);
	microdelay(10);
	rebootcmd_hook = arm32rebootcmd;	/* port/rebootcmd.c */
	arm32rebootready = 1;
}

void
arm32rebootdownload(void)
{
	if(!arm32rebootready)
		for(;;)
			__asm__ volatile("wfi");

	splhi();
	rebootdl_kernelmap();
	mmwr(Inform2, RebootInform2);
	mmwr(Inform3, rebootdl_magic(RebootDownload));
	__asm__ volatile("dsb; isb" ::: "memory");
	adiwr(AnaRstStatus, HwrstNormal);
	if(rebootdl_wdgarm(rebootdl_wdgcount(50)) < 0)
		for(;;)
			__asm__ volatile("wfi");
	for(;;)
		__asm__ volatile("wfi");
}

/*
 * A normal reboot clears the magic first, so the hang watchdog's armed
 * magic cannot turn it into a download boot.
 */
void
arm32rebootnormal(void)
{
	if(!arm32rebootready)
		for(;;)
			__asm__ volatile("wfi");

	splhi();
	rebootdl_kernelmap();
	mmwr(Inform3, rebootdl_magic(RebootNone));
	__asm__ volatile("dsb; isb" ::: "memory");
	adiwr(AnaRstStatus, HwrstNormal);
	if(rebootdl_wdgarm(rebootdl_wdgcount(50)) < 0)
		for(;;)
			__asm__ volatile("wfi");
	for(;;)
		__asm__ volatile("wfi");
}

void
arm32rebootcmd(int argc, char **argv)
{
	if(argc > 0 && argv != nil && argv[0] != nil &&
	   strcmp(argv[0], "download") == 0)
		arm32rebootdownload();
	arm32rebootnormal();
}

/*
 * The hang watchdog: set the download magic BEFORE arming, then kick in
 * the timer interrupt.  A hang stops the kicks and the chip watchdog
 * resets to download.  ARM32WATCHDOG=1 selects this; without it the
 * watchdog stays disarmed and only panic/explicit download use it.
 */
void
arm32watchdoginit(void)
{
	Mpl pl;

	if(!arm32rebootready)
		return;
	pl = splhi();
	rebootdl_kernelmap();
	mmwr(Inform3, rebootdl_magic(RebootDownload));
	__asm__ volatile("dsb; isb" ::: "memory");
	rebootdl_hangcnt = rebootdl_wdgcount_hang(HangMs);
	rebootdl_ticks = 0;
	if(rebootdl_wdgarm(rebootdl_hangcnt) == 0)
		rebootdl_armed = 1;
	splx(pl);
}

/* Once a second from the timer interrupt; the load registers reload it. */
void
arm32watchdogtick(void)
{
	if(!rebootdl_armed)
		return;
	if(++rebootdl_ticks < HZ)
		return;
	rebootdl_ticks = 0;
	adiwr(Wdg + WdgLoadHigh, (rebootdl_hangcnt >> 16) & 0xffff);
	adiwr(Wdg + WdgLoadLow, rebootdl_hangcnt & 0xffff);
}

#ifdef ARM32TESTREBOOTDL
void
arm32rebootdltest(void)
{
	Proc *up = externup();
	static char *download[] = { "download" };
	int i;

	for(i = 15; i > 0; i--){
		print("reboot: download in %d s\n", i);
		tsleep(&up->sleep, return0, 0, 1000);
	}
	print("reboot: download now\n");
	arm32rebootcmd(1, download);
}
#endif
