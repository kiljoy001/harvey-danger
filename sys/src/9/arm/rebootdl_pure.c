#include "rebootdl.h"

/*
 * Pure arithmetic for the reboot-to-download path, checked by
 * util/arm/test_reboot.c.  The magic is the vendor's
 * REBOOT_MODE_PREFIX | REBOOT_MODE_* (sec-reboot.c:68-70,105-106).
 */
unsigned
rebootdl_magic(unsigned mode)
{
	return RebootPrefix | (mode & 0xf);
}

/*
 * The vendor's sprd_turnon_watchdog() count, copied exactly
 * (watchdog.c:59): cnt = (ms * 1000) / WDG_CLK.  For the reboot path the
 * result (1 for 50 ms) is an immediate reset, which is what is wanted.
 */
unsigned
rebootdl_wdgcount(unsigned ms)
{
	return (unsigned)(((unsigned long long)ms * 1000) / RebootWdgClk);
}

/*
 * A watchdog that must survive normal running: the counter runs at
 * WDG_CLK (32.768 kHz), so a millisecond timeout is ms * 32768 / 1000
 * ticks.  This is deliberately not the vendor formula, whose units are
 * off by 1000^2 for a millisecond argument (doc gap 2).
 */
unsigned
rebootdl_wdgcount_hang(unsigned ms)
{
	return (unsigned)(((unsigned long long)ms * RebootWdgClk) / 1000);
}
