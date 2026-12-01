#include <stdio.h>
#include "rebootdl.h"

static int fails;

static void
check(char *what, unsigned got, unsigned want)
{
	if(got != want){
		printf("FAIL %-20s got %#x want %#x\n", what, got, want);
		fails++;
	}
}

int
main(void)
{
	/* sec-reboot.c:68-70,105-106: PREFIX | DOWNLOAD. */
	check("magic download", rebootdl_magic(RebootDownload), 0x12345671);
	check("magic none", rebootdl_magic(RebootNone), 0x12345670);
	check("magic recovery", rebootdl_magic(RebootRecovery), 0x12345674);
	check("inform2", RebootInform2, 0x12345678);

	/* watchdog.c:59 with WDG_CLK 32768: 50*1000/32768 = 1. */
	check("vendor count 50", rebootdl_wdgcount(50), 1);
	check("vendor count 1000", rebootdl_wdgcount(1000), 30);

	/* Corrected: 15000 ms * 32768 / 1000 = 491520. */
	check("hang count 15000", rebootdl_wdgcount_hang(15000), 491520);
	check("hang count 1000", rebootdl_wdgcount_hang(1000), 32768);

	/*
	 * The register sequence table.  Order and values are the vendor's:
	 * sec-reboot.c:93,105-106 (INFORM), watchdog.c:47-49 (RST status),
	 * watchdog.c:62-69 (ANA clocks, lock, NEW_VER, load, CNT|RST, lock).
	 */
	{
		RebootOp o[16];
		int n;

		n = rebootdl_reboot_seq(o, 16, RebootDownload);
		check("dl seq n", n, 12);
		check("dl 0 op", o[0].op, RebootOpRaw);
		check("dl 0 reg", o[0].reg, RebootRegInform2);
		check("dl 0 val", o[0].val, 0x12345678);
		check("dl 1 reg", o[1].reg, RebootRegInform3);
		check("dl 1 val", o[1].val, 0x12345671);
		check("dl 2 reg", o[2].reg, RebootRegAnaRstStatus);
		check("dl 2 val", o[2].val, 0x40);
		check("dl 3 op", o[3].op, RebootOpSet);
		check("dl 3 reg", o[3].reg, RebootRegAnaAgen);
		check("dl 3 val", o[3].val, 1 << 2);
		check("dl 4 reg", o[4].reg, RebootRegAnaRtcClkEn);
		check("dl 5 val", o[5].val, 0xE551);
		check("dl 6 val", o[6].val, RebootWdgNewVer);
		check("dl 7 val", o[7].val, 0);
		check("dl 8 val", o[8].val, 1);
		check("dl 9 op", o[9].op, RebootOpPoll);
		check("dl 9 val", o[9].val, RebootWdgLdBsy);
		check("dl 10 val", o[10].val,
			RebootWdgCntEn | RebootWdgRstEn);
		check("dl 11 val", o[11].val, (unsigned)(unsigned short)~0xE551);

		n = rebootdl_reboot_seq(o, 16, RebootNone);
		check("normal seq n", n, 12);
		check("normal inform3", o[1].val, 0x12345670);

		n = rebootdl_wdg_seq(o, 16, 491520);
		check("wdg seq n", n, 9);
		check("wdg high", o[4].val, 7);
		check("wdg low", o[5].val, 0x8000);

		n = rebootdl_hang_seq(o, 16, 491520);
		check("hang seq n", n, 14);
		check("hang inform2", o[0].reg, RebootRegInform2);
		check("hang inform2 val", o[0].val, 0x12345678);
		check("hang inform3", o[1].reg, RebootRegInform3);
		check("hang inform3 val", o[1].val, 0x12345671);
		check("hang rst", o[2].reg, RebootRegAnaRstStatus);
		check("hang rst val", o[2].val, 0x40);
		check("hang ap", o[3].reg, RebootRegApWdgCtrl);
		check("hang ap op", o[3].op, RebootOpMmioClear);
		check("hang ap val", o[3].val, 0xa);
		check("hang ca7", o[4].reg, RebootRegCa7WdgCtrl);
		check("hang ca7 op", o[4].op, RebootOpMmioClear);
		check("hang ca7 val", o[4].val, 0xb);
		check("hang agen", o[5].reg, RebootRegAnaAgen);
		check("hang high", o[9].val, 7);
		check("hang low", o[10].val, 0x8000);

		check("seq too small",
			(unsigned)rebootdl_reboot_seq(o, 11, RebootDownload),
			(unsigned)-1);
	}

	/* Pre-arm part and read-back verification. */
	{
		RebootOp o[16];
		int n;

		n = rebootdl_hang_prepare_seq(o, 16);
		check("prep n", n, 5);
		check("prep inf2", o[0].reg, RebootRegInform2);
		check("prep inf2 v", o[0].val, 0x12345678);
		check("prep inf3", o[1].reg, RebootRegInform3);
		check("prep inf3 v", o[1].val, 0x12345671);
		check("prep rst", o[2].val, 0x40);
		check("prep ap", o[3].op, RebootOpMmioClear);
		check("prep ca7", o[4].val, 0xb);

		check("verify ok",
			rebootdl_verify(0x12345678, 0x12345671, 0x40, 0, 0), 0);
		check("verify inf2",
			rebootdl_verify(0, 0x12345671, 0x40, 0, 0), 1);
		check("verify inf3",
			rebootdl_verify(0x12345678, 0, 0x40, 0, 0), 2);
		check("verify rst",
			rebootdl_verify(0x12345678, 0x12345671, 0, 0, 0), 3);
		check("verify ap",
			rebootdl_verify(0x12345678, 0x12345671, 0x40, 0xa, 0), 4);
		check("verify ca7",
			rebootdl_verify(0x12345678, 0x12345671, 0x40, 0, 0xb), 5);
	}

	/* Console/rc command parser, host-testable part. */
	check("cmd download", (unsigned)rebootdl_mode("download"),
		RebootDownload);
	check("cmd reboot", (unsigned)rebootdl_mode("reboot"), RebootNone);
	check("cmd nil", (unsigned)rebootdl_mode(0), RebootNone);
	check("cmd empty", (unsigned)rebootdl_mode(""), RebootNone);
	check("cmd unknown", (unsigned)rebootdl_mode("foo"), (unsigned)-1);

	/* Automatic arms are on unless ARM32NODOWNLOAD is compiled in. */
	check("auto default", rebootdl_autoenabled(0), 1);
	check("auto disabled", rebootdl_autoenabled(1), 0);

	if(fails)
		printf("%d reboot case(s) FAILED\n", fails);
	else
		printf("all reboot cases PASS\n");
	return fails != 0;
}
