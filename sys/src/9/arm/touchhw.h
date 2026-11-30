#ifndef HARVEY_TOUCHHW_H
#define HARVEY_TOUCHHW_H

int	adi_ldo_pd_bit(void);
unsigned adi_voltage_trim(int min_uV, int step_uV, int target_uV);
unsigned i2c_clkdiv(unsigned apb_hz, unsigned freq_hz);
unsigned i2c_start_cmd(int addr, int rd);
unsigned i2c_write_cmd(int byte, int stop);
unsigned i2c_read_cmd(int stop);

/*
 * The Sprd I2C command sequence, separated from the register access so the
 * host tests can drive it against a fake controller.  Register offsets and
 * bits follow the vendor driver (i2c-sprd.c:42-78).
 */
typedef struct I2cBus I2cBus;
struct I2cBus {
	unsigned (*rd)(I2cBus *, unsigned);
	void (*wr)(I2cBus *, unsigned, unsigned);
	void (*delay)(I2cBus *);
	void *aux;
};

int	i2c_seq_start(I2cBus *, int addr, int rd);
int	i2c_seq_write(I2cBus *, unsigned char b, int stop);
int	i2c_seq_read(I2cBus *, unsigned char *b, int stop);
int	i2c_seq_reg_read(I2cBus *, int addr, unsigned char r0, unsigned char r1,
	unsigned char *b, int n);
int	i2c_seq_read_cont(I2cBus *, int addr, unsigned char *b, int n);

#endif
