#ifndef HARVEY_TOUCHHW_H
#define HARVEY_TOUCHHW_H

int	adi_ldo_pd_bit(void);
unsigned adi_voltage_trim(int min_uV, int step_uV, int target_uV);
unsigned i2c_clkdiv(unsigned apb_hz, unsigned freq_hz);
unsigned i2c_start_cmd(int addr, int rd);
unsigned i2c_write_cmd(int byte, int stop);
unsigned i2c_read_cmd(int stop);

#endif
