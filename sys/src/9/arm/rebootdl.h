#ifndef HARVEY_REBOOTDL_H
#define HARVEY_REBOOTDL_H

/*
 * Reboot-to-download (Samsung Odin) constants and the pure arithmetic.
 * The vendor values are in doc/boards/goyave/reboot-download.md and
 * linux/arch/arm/mach-sc/sec-reboot.c:68-70.
 */
enum {
	RebootPrefix	= 0x12345670,
	RebootNone	= 0,
	RebootDownload	= 1,
	RebootUpload	= 2,
	RebootRecovery	= 4,
	RebootArm11Fota	= 5,
	RebootInform2	= 0x12345678,	/* "don't enter lpm mode" */
	RebootWdgClk	= 32768,	/* WDG_CLK, watchdog.h:89 */
	RebootWdgKey	= 0xE551,	/* WDG_UNLOCK_KEY, watchdog.h:90 */
};

/* SPRD_INFORM3 value: prefix | mode (the download path is mode 1). */
unsigned rebootdl_magic(unsigned mode);

/*
 * Parse the console/rc reboot argument: nil, "" or "reboot" -> RebootNone;
 * "download" -> RebootDownload; anything else -> -1.  The '#c/reboot'
 * command path is devcons.c:1333-1352 -> rebootcmd.c:56-62.
 */
int rebootdl_mode(const char *cmd);

/*
 * Automatic arming (panic/fault + hang watchdog).  Default 1 on goyave;
 * ARM32NODOWNLOAD compiles it to 0, leaving the explicit '#c/reboot
 * download' command available.  Pure so the policy is host-tested.
 */
int rebootdl_autoenabled(int nodownload);

/* The vendor formula, copied exactly (watchdog.c:59). */
unsigned rebootdl_wdgcount(unsigned ms);

/* The corrected timeout for a watchdog that must not fire immediately:
 * ms * 32768 / 1000 ticks.  The vendor formula is wrong by 1000^2 for a
 * millisecond argument; see the doc's gap 2. */
unsigned rebootdl_wdgcount_hang(unsigned ms);

/*
 * The vendor register sequence as data, so order, values and polarity are
 * host-tested rather than only written in the kernel.  Sources:
 * sec-reboot.c:93,105-106,127 and watchdog.c:25-70, with the bit names
 * from watchdog.h:96-135 and __regs_ana_glb.h:126,148.
 */
enum {
	RebootOpSet = 0,	/* read-modify-write OR */
	RebootOpRaw = 1,	/* 32-bit store of the 16-bit value */
	RebootOpPoll = 2,	/* read until (value & val) == 0 */
	RebootOpMmioClear = 3,	/* direct MMIO read/AND ~val/write */
	RebootOpClear = 4,	/* ADI read/AND ~val/write */
};

enum {
	RebootRegInform2,
	RebootRegInform3,
	RebootRegAnaRstStatus,
	RebootRegAnaAgen,
	RebootRegAnaRtcClkEn,
	RebootRegWdgCtrl,
	RebootRegWdgLoadHigh,
	RebootRegWdgLoadLow,
	RebootRegWdgIntRaw,
	RebootRegWdgLock,
	RebootRegApWdgCtrl,
	RebootRegCa7WdgCtrl,
};

enum {
	RebootAnaWdgEn	 = 1 << 2,	/* __regs_ana_glb.h:126 */
	RebootAnaRtcWdgEn = 1 << 2,	/* __regs_ana_glb.h:148 */
	RebootWdgCntEn	 = 1 << 1,	/* watchdog.h:112 */
	RebootWdgNewVer	 = 1 << 2,
	RebootWdgRstEn	 = 1 << 3,
	RebootWdgLdBsy	 = 1 << 4,	/* watchdog.h:115 */
	RebootHwrstNormal = 0x40,	/* watchdog.h:219 */
	RebootApWdgCtrl = 0x40290008,	/* SPRD_WDG_PHYS + 0x08 */
	RebootCa7WdgCtrl = 0x40320008,	/* SPRD_CA7WDG_PHYS + 0x08 */
	RebootApWdgStop = (1 << 1) | (1 << 3),	/* CNT_EN|RST_EN */
	RebootCa7WdgStop = (1 << 1) | (1 << 3) | (1 << 0), /* +INT_EN */
};

typedef struct RebootOp RebootOp;
struct RebootOp {
	int op;
	int reg;
	unsigned val;
};

/* Full reboot sequence: INFORM2/3, ANA_RST_STATUS, then the watchdog. */
int rebootdl_reboot_seq(RebootOp *ops, int max, unsigned mode);

/* The watchdog arm/flush sequence alone (no kick). */
int rebootdl_wdg_seq(RebootOp *ops, int max, unsigned cnt);

/* The hang path: full magic + AP/CA7 disable, then the watchdog. */
int rebootdl_hang_seq(RebootOp *ops, int max, unsigned cnt);

/* The pre-arm part only (magic + AP/CA7 disable); 5 ops. */
int rebootdl_hang_prepare_seq(RebootOp *ops, int max);

/*
 * Verify the read-back before arming: INFORM2/3 and ANA_RST_STATUS must
 * match, and the AP/CA7 enable bits must be clear.  Returns 0 or a
 * negative step (1 INFORM2, 2 INFORM3, 3 RST, 4 AP, 5 CA7).
 */
int rebootdl_verify(unsigned v2, unsigned v3, unsigned rst, unsigned ap,
	unsigned ca7);

#endif
