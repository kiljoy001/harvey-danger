#include "touchhw.h"

/*
 * Pure encodings, checked by util/arm/test_touchhw.c.  The register facts
 * are from the vendor-sc tree:
 *   - vddsim2 power-down bit 3: mach/chip_x30g/__regs_ana_sc2723_glb.h:219
 *   - voltage trim is (target - min + step - 1) / step
 *   - I2C command bits: i2c-sprd.c:42-78
 */
enum {
	I2cStart = 1 << 5,
	I2cWrite = 1 << 2,
	I2cRead = 1 << 3,
	I2cStop = 1 << 4,
	I2cTxAck = 1 << 1,
};

int
adi_ldo_pd_bit(void)
{
	return 3;
}

unsigned
adi_voltage_trim(int min_uV, int step_uV, int target_uV)
{
	if(step_uV <= 0 || target_uV <= min_uV)
		return 0;
	return (unsigned)((target_uV - min_uV + step_uV - 1) / step_uV);
}

unsigned
i2c_clkdiv(unsigned apb_hz, unsigned freq_hz)
{
	if(freq_hz == 0)
		return 0;
	return apb_hz / (4 * freq_hz) - 1;
}

unsigned
i2c_start_cmd(int addr, int rd)
{
	unsigned a = ((unsigned)(addr & 0x7f) << 1) | (rd ? 1 : 0);

	return (a << 8) | I2cStart | I2cWrite;
}

unsigned
i2c_write_cmd(int byte, int stop)
{
	return ((unsigned)(byte & 0xff) << 8) | I2cWrite |
		(stop ? I2cStop : 0);
}

unsigned
i2c_read_cmd(int stop)
{
	return I2cRead | (stop ? I2cStop | I2cTxAck : 0);
}
