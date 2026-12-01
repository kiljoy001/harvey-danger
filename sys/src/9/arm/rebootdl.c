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
int arm32rebootauto;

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
 * Execute the host-tested sequence table.  The logical register names in
 * rebootdl.h map to the vendor physical addresses here; the order, values
 * and polarity are the table's (sec-reboot.c:93,105-106; watchdog.c:47-49,
 * 62-69; bits watchdog.h:112-115 and __regs_ana_glb.h:126,148).
 */
static u32
rebootdl_regaddr(int reg)
{
	switch(reg){
	case RebootRegInform2:		return Inform2;
	case RebootRegInform3:		return Inform3;
	case RebootRegAnaRstStatus:	return AnaRstStatus;
	case RebootRegAnaAgen:		return AnaAgen;
	case RebootRegAnaRtcClkEn:	return AnaRtcClkEn;
	case RebootRegWdgCtrl:		return Wdg + WdgCtrl;
	case RebootRegWdgLoadHigh:	return Wdg + WdgLoadHigh;
	case RebootRegWdgLoadLow:	return Wdg + WdgLoadLow;
	case RebootRegWdgIntRaw:	return Wdg + WdgIntRaw;
	case RebootRegWdgLock:		return Wdg + WdgLock;
	case RebootRegApWdgCtrl:	return RebootApWdgCtrl;
	case RebootRegCa7WdgCtrl:	return RebootCa7WdgCtrl;
	}
	return 0;
}

static int
rebootdl_runop(RebootOp *op)
{
	u32 a, v;
	int i;

	a = rebootdl_regaddr(op->reg);
	if(a == 0)
		return -1;
	switch(op->op){
	case RebootOpSet:
		return adiset(a, op->val);
	case RebootOpRaw:
		adiwr(a, op->val);
		return 0;
	case RebootOpPoll:
		for(i = 0; i < 10000; i++){
			if(adird(a, &v) == 0 && (v & op->val) == 0)
				return 0;
			microdelay(1);
		}
		return -1;
	case RebootOpMmioClear:
		mmwr(a, mmrd(a) & ~op->val);
		return 0;
	case RebootOpClear:
		if(adird(a, &v) < 0)
			return -1;
		adiwr(a, v & ~op->val);
		return 0;
	}
	return -1;
}

static int
rebootdl_runseq(RebootOp *ops, int n)
{
	int i;

	if(n < 0)
		return -1;
	for(i = 0; i < n; i++)
		if(rebootdl_runop(&ops[i]) < 0)
			return -1;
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
#ifdef ARM32NODOWNLOAD
	arm32rebootauto = rebootdl_autoenabled(1);
#else
	arm32rebootauto = rebootdl_autoenabled(0);
#endif
	arm32rebootready = 1;
}

void
arm32rebootdownload(void)
{
	RebootOp ops[16];
	int n;

	if(!arm32rebootready)
		for(;;)
			__asm__ volatile("wfi");

	splhi();
	rebootdl_kernelmap();
	n = rebootdl_reboot_seq(ops, nelem(ops), RebootDownload);
	if(rebootdl_runseq(ops, n) < 0)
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
	RebootOp ops[16];
	int n;

	if(!arm32rebootready)
		for(;;)
			__asm__ volatile("wfi");

	splhi();
	rebootdl_kernelmap();
	n = rebootdl_reboot_seq(ops, nelem(ops), RebootNone);
	if(rebootdl_runseq(ops, n) < 0)
		for(;;)
			__asm__ volatile("wfi");
	for(;;)
		__asm__ volatile("wfi");
}

void
arm32rebootcmd(int argc, char **argv)
{
	const char *cmd = argc > 0 && argv != nil ? argv[0] : nil;

	if(rebootdl_mode(cmd) == RebootDownload)
		arm32rebootdownload();
	arm32rebootnormal();
}

/*
 * The hang watchdog (default on goyave): set the download magic BEFORE
 * arming, then kick in the timer interrupt.  A hang stops the kicks and
 * the chip watchdog resets to download.  A normal reboot clears the
 * magic first (arm32rebootnormal).
 */
int
arm32watchdoginit(void)
{
	RebootOp ops[16];
	RebootOp off = { RebootOpClear, RebootRegWdgCtrl,
		RebootWdgCntEn | RebootWdgRstEn };
	Mpl pl;
	u32 v2, v3, rst, ap, ca7;
	int n, why;

	if(!arm32rebootready)
		return -1;
	pl = splhi();
	rebootdl_kernelmap();
	rebootdl_hangcnt = rebootdl_wdgcount_hang(HangMs);
	rebootdl_ticks = 0;

	/* Magic + AP/CA7 disable first, then read back before arming. */
	n = rebootdl_hang_prepare_seq(ops, nelem(ops));
	if(rebootdl_runseq(ops, n) < 0){
		print("reboot: prepare failed\n");
		goto fail;
	}
	v2 = mmrd(Inform2);
	v3 = mmrd(Inform3);
	rst = 0;
	if(adird(AnaRstStatus, &rst) < 0)
		rst = ~0u;
	ap = mmrd(RebootApWdgCtrl);
	ca7 = mmrd(RebootCa7WdgCtrl);
	why = rebootdl_verify(v2, v3, rst, ap, ca7);
	if(why != 0){
		print("reboot: verify failed %d (inf2 %#x inf3 %#x rst %#x "
			"ap %#x ca7 %#x)\n", why, v2, v3, rst, ap, ca7);
		goto fail;
	}

	n = rebootdl_wdg_seq(ops, nelem(ops), rebootdl_hangcnt);
	if(rebootdl_runseq(ops, n) < 0){
		print("reboot: arm failed\n");
		goto fail;
	}
	rebootdl_armed = 1;
	splx(pl);
	return 0;

fail:
	rebootdl_runseq(&off, 1);
	rebootdl_armed = 0;
	splx(pl);
	return -1;
}

#ifdef ARM32TESTHANG
void
arm32hangtest(void)
{
	splhi();
	print("hang: watchdog armed, interrupts off, no kicks\n");
	for(;;)
		__asm__ volatile("wfi");
}
#endif

/* Once a second from the timer interrupt; the load registers reload it. */
void
arm32watchdogtick(void)
{
	if(!rebootdl_armed)
		return;
	if(++rebootdl_ticks < HZ)
		return;
	rebootdl_ticks = 0;
	adiwr(rebootdl_regaddr(RebootRegWdgLoadHigh),
		(rebootdl_hangcnt >> 16) & 0xffff);
	adiwr(rebootdl_regaddr(RebootRegWdgLoadLow),
		rebootdl_hangcnt & 0xffff);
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
