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

static int
addop(RebootOp *ops, int max, int n, int op, int reg, unsigned val)
{
	if(n < 0 || n >= max)
		return -1;
	ops[n].op = op;
	ops[n].reg = reg;
	ops[n].val = val;
	return n + 1;
}

int
rebootdl_wdg_seq(RebootOp *ops, int max, unsigned cnt)
{
	int n = 0;

	if(ops == 0)
		return -1;
	/* watchdog.c:62-69; bits watchdog.h:112-115. */
	n = addop(ops, max, n, RebootOpSet, RebootRegAnaAgen, RebootAnaWdgEn);
	n = addop(ops, max, n, RebootOpSet, RebootRegAnaRtcClkEn,
		RebootAnaRtcWdgEn);
	n = addop(ops, max, n, RebootOpRaw, RebootRegWdgLock, RebootWdgKey);
	n = addop(ops, max, n, RebootOpSet, RebootRegWdgCtrl, RebootWdgNewVer);
	n = addop(ops, max, n, RebootOpRaw, RebootRegWdgLoadHigh,
		(cnt >> 16) & 0xffff);
	n = addop(ops, max, n, RebootOpRaw, RebootRegWdgLoadLow, cnt & 0xffff);
	n = addop(ops, max, n, RebootOpPoll, RebootRegWdgIntRaw, RebootWdgLdBsy);
	n = addop(ops, max, n, RebootOpSet, RebootRegWdgCtrl,
		RebootWdgCntEn | RebootWdgRstEn);
	n = addop(ops, max, n, RebootOpRaw, RebootRegWdgLock,
		(unsigned)(unsigned short)~RebootWdgKey);
	return n;
}

int
rebootdl_hang_prepare_seq(RebootOp *ops, int max)
{
	int n = 0;

	if(ops == 0)
		return -1;
	/* The full vendor magic: INFORM2 (sec-reboot.c:93), INFORM3
	 * (:105-106), ANA_RST_STATUS (watchdog.c:47-49). */
	n = addop(ops, max, n, RebootOpRaw, RebootRegInform2, RebootInform2);
	n = addop(ops, max, n, RebootOpRaw, RebootRegInform3,
		rebootdl_magic(RebootDownload));
	n = addop(ops, max, n, RebootOpRaw, RebootRegAnaRstStatus,
		RebootHwrstNormal);
	/* Stop the AP and CA7 watchdogs; the stock kernel feeds all three
	 * (FEED_ALL_WDG, watchdog.h:127-133), but our kick only feeds the
	 * chip.  DISABLE_ALL_WDG clears AP CNT|RST and CA7 CNT|RST|INT
	 * (watchdog.h:146-151); the controls are direct MMIO
	 * (glb.c:69-78), unlike the ADI chip WDG. */
	n = addop(ops, max, n, RebootOpMmioClear, RebootRegApWdgCtrl,
		RebootApWdgStop);
	n = addop(ops, max, n, RebootOpMmioClear, RebootRegCa7WdgCtrl,
		RebootCa7WdgStop);
	return n;
}

int
rebootdl_verify(unsigned v2, unsigned v3, unsigned rst, unsigned ap,
	unsigned ca7)
{
	if(v2 != RebootInform2)
		return 1;
	if(v3 != rebootdl_magic(RebootDownload))
		return 2;
	if(rst != RebootHwrstNormal)
		return 3;
	if((ap & RebootApWdgStop) != 0)
		return 4;
	if((ca7 & RebootCa7WdgStop) != 0)
		return 5;
	return 0;
}

int
rebootdl_hang_seq(RebootOp *ops, int max, unsigned cnt)
{
	int n = 0;

	if(ops == 0)
		return -1;
	n = rebootdl_hang_prepare_seq(ops, max);
	if(n < 0)
		return -1;
	/* The chip watchdog ops go after the magic; append by shifting. */
	{
		RebootOp w[16];
		int i, m;

		m = rebootdl_wdg_seq(w, 16, cnt);
		if(m < 0)
			return -1;
		for(i = 0; i < m; i++)
			n = addop(ops, max, n, w[i].op, w[i].reg, w[i].val);
	}
	return n;
}

int
rebootdl_reboot_seq(RebootOp *ops, int max, unsigned mode)
{
	int n = 0;

	if(ops == 0)
		return -1;
	/* sec-reboot.c:93,105-106; watchdog.c:47-49. */
	n = addop(ops, max, n, RebootOpRaw, RebootRegInform2, RebootInform2);
	n = addop(ops, max, n, RebootOpRaw, RebootRegInform3,
		rebootdl_magic(mode));
	n = addop(ops, max, n, RebootOpRaw, RebootRegAnaRstStatus,
		RebootHwrstNormal);
	if(n < 0)
		return -1;
	{
		RebootOp w[16];
		int i, m;

		m = rebootdl_wdg_seq(w, 16, rebootdl_wdgcount(50));
		if(m < 0)
			return -1;
		for(i = 0; i < m; i++)
			n = addop(ops, max, n, w[i].op, w[i].reg, w[i].val);
	}
	return n;
}

static int
streq(const char *a, const char *b)
{
	while(*a != 0 && *a == *b){
		a++;
		b++;
	}
	return *a == *b;
}

int
rebootdl_mode(const char *cmd)
{
	if(cmd == 0 || cmd[0] == 0 || streq(cmd, "reboot"))
		return RebootNone;
	if(streq(cmd, "download"))
		return RebootDownload;
	return -1;
}

int
rebootdl_autoenabled(int nodownload)
{
	return nodownload ? 0 : 1;
}
