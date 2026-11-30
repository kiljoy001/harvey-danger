#include <stdio.h>
#include "touchhw.h"

static int fails;

static void
eq(char *what, unsigned got, unsigned want)
{
	if(got != want){
		printf("FAIL %-18s got %#x want %#x\n", what, got, want);
		fails++;
	}
}

int
main(void)
{
	/* vddsim2: DTS 0x40038814 mask 0x8; header BIT_LDO_SIM2_PD BIT(3). */
	eq("ldo pd bit", adi_ldo_pd_bit(), 3);
	/* 1.2 V base, 10 mV step, 3.3 V target -> 210. */
	eq("voltage trim", adi_voltage_trim(1200000, 10000, 3300000), 210);
	/* 26 MHz APB, 400 kHz: 26e6/(4*400e3)-1 = 15. */
	eq("i2c 400k div", i2c_clkdiv(26000000, 400000), 15);
	eq("i2c 100k div", i2c_clkdiv(26000000, 100000), 64);
	/* start + 0x48 write: (0x90<<8)|START|WRITE */
	eq("i2c start w", i2c_start_cmd(0x48, 0), 0x9024);
	eq("i2c start r", i2c_start_cmd(0x48, 1), 0x9124);
	/* byte 0x01, stop: (0x01<<8)|WRITE|STOP */
	eq("i2c write stop", i2c_write_cmd(0x01, 1), 0x0114);
	eq("i2c write", i2c_write_cmd(0x01, 0), 0x0104);
	/* READ|STOP|TX_ACK, READ alone */
	eq("i2c read stop", i2c_read_cmd(1), 0x001a);
	eq("i2c read", i2c_read_cmd(0), 0x0008);

	if(fails)
		printf("%d adi/i2c encoding case(s) FAILED\n", fails);
	else
		printf("all adi/i2c encoding cases PASS\n");
	return fails != 0;
}
