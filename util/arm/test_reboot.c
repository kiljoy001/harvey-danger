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

	if(fails)
		printf("%d reboot case(s) FAILED\n", fails);
	else
		printf("all reboot cases PASS\n");
	return fails != 0;
}
