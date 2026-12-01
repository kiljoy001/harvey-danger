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

/* The vendor formula, copied exactly (watchdog.c:59). */
unsigned rebootdl_wdgcount(unsigned ms);

/* The corrected timeout for a watchdog that must not fire immediately:
 * ms * 32768 / 1000 ticks.  The vendor formula is wrong by 1000^2 for a
 * millisecond argument; see the doc's gap 2. */
unsigned rebootdl_wdgcount_hang(unsigned ms);

#endif
