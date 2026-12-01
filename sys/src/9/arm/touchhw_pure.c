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

/*
 * The I2C command sequence, transcribed from i2c-sprd.c.
 *
 * Register offsets 0x00 (CTL) and 0x04 (CMD) and the command bits are at
 * i2c-sprd.c:42-70.  CTL and CMD have *different* bit layouts: INT/ACK/BUSY
 * are CTL bits 0/1/2, while the command ACK/BUSY are CMD bits 6/7.  Mixing
 * them is what made every read return the address byte: the interrupt was
 * acknowledged while the transfer was still busy, so CMD[15:8] still held
 * the byte that had just been written.
 */
enum {
	SeqCtl		= 0x00,
	SeqCmd		= 0x04,

	SeqCtlInt	= 1 << 0,
	SeqCtlAck	= 1 << 1,
	SeqCtlBusy	= 1 << 2,
	SeqCtlIe	= 1 << 3,
	SeqCtlEn	= 1 << 4,

	SeqCmdIntAck	= 1 << 0,
	SeqCmdTxAck	= 1 << 1,
	SeqCmdWrite	= 1 << 2,
	SeqCmdRead	= 1 << 3,
	SeqCmdStop	= 1 << 4,
	SeqCmdStart	= 1 << 5,
	SeqCmdAck	= 1 << 6,
	SeqCmdBusy	= 1 << 7,

	SeqPoll		= 5000,
};

static int
seqwait(I2cBus *b, unsigned reg, unsigned bit, int set)
{
	int i;

	for(i = 0; i < SeqPoll; i++){
		if((((b->rd(b, reg)) & bit) != 0) == set)
			return 0;
		if(b->delay != 0)
			b->delay(b);
	}
	return -1;
}

/*
 * Acknowledge the interrupt the way i2c-sprd.c:166-177 does: keep the data
 * bits, write INT_ACK, and only once the controller is no longer busy.
 */
static void
seqclrint(I2cBus *b)
{
	b->wr(b, SeqCmd, (b->rd(b, SeqCmd) & 0xff00) | SeqCmdIntAck);
}

/*
 * i2c-sprd.c:188-203: wait for INT, wait for BUSY to clear, acknowledge the
 * interrupt, then wait for ACK.  The BUSY wait before the acknowledge is not
 * optional: an INT_ACK write while BUSY is set is dropped by the controller,
 * the interrupt then stays asserted, and the next command sees a stale INT
 * and reads CMD[15:8] before the transfer has run.
 */
static int
seqdone(I2cBus *b)
{
	if(seqwait(b, SeqCtl, SeqCtlInt, 1) < 0)
		return -1;
	if(seqwait(b, SeqCmd, SeqCmdBusy, 0) < 0)
		return -2;
	seqclrint(b);
	if(seqwait(b, SeqCmd, SeqCmdAck, 0) < 0)
		return -3;
	return 0;
}

int
i2c_seq_start(I2cBus *b, int addr, int rd)
{
	unsigned a = ((unsigned)(addr & 0x7f) << 1) | (rd ? 1 : 0);

	/* i2c-sprd.c:267-302: enable the block, then START|WRITE|address. */
	b->wr(b, SeqCtl, b->rd(b, SeqCtl) | SeqCtlEn | SeqCtlIe);
	b->wr(b, SeqCmd, (a << 8) | SeqCmdStart | SeqCmdWrite);
	return seqdone(b);
}

int
i2c_seq_write(I2cBus *b, unsigned char v, int stop)
{
	/* i2c-sprd.c:205-221. */
	b->wr(b, SeqCmd, ((unsigned)v << 8) | SeqCmdWrite |
		(stop ? SeqCmdStop : 0));
	return seqdone(b);
}

int
i2c_seq_read(I2cBus *b, unsigned char *v, int stop)
{
	/* i2c-sprd.c:223-247: the received byte lands in CMD[15:8]. */
	b->wr(b, SeqCmd, SeqCmdRead | (stop ? SeqCmdStop | SeqCmdTxAck : 0));
	if(seqdone(b) < 0)
		return -1;
	*v = (unsigned char)(b->rd(b, SeqCmd) >> 8);
	return 0;
}

/*
 * Continue an event read: mms_i2c_read_next (melfas_mms400.c:111-147) is a
 * plain I2C read with no register phase, continuing the packet buffer the
 * first transfer started.  Reading to the end deasserts INT (M4HP: 0x5bf0
 * / 0x375c).
 */
int
i2c_seq_read_cont(I2cBus *b, int addr, unsigned char *v, int n)
{
	int i, rc;

	if(n <= 0)
		return 0;
	if(i2c_seq_start(b, addr, 1) < 0)
		return -1;
	for(i = 0; i < n; i++){
		rc = i2c_seq_read(b, &v[i], i == n - 1);
		if(rc < 0)
			return rc;
	}
	return 0;
}

/*
 * One MIP packet, the vendor's ISR read: 1+event_size bytes at R0=2/R1=0x10
 * (info byte plus the first event; melfas_mms400.c:493-499), then a
 * continuation read with no register phase for the rest
 * (mms_i2c_read_next, melfas_mms400.c:111-147, called at :514-516).  The
 * info byte's low 7 bits are the total event-data length; reading to the
 * end is what deasserts INT (M4HP 0x5bf0 -> 0x375c).
 *
 * A size smaller than event_size is legal for an alert packet (info bit 7,
 * one type byte); the caller's parser decides.  A size that does not fit
 * the buffer is rejected before the first read, so the caller's array is
 * never overrun.
 */
int
touch_packet_read(I2cBus *b, int addr, int esize, unsigned char *v, int max,
	int *size)
{
	int sz, rc;

	if(b == 0 || v == 0 || size == 0)
		return -1;
	if(esize <= 0 || esize > 128 || max < 1 + esize)
		return -1;
	if(i2c_seq_reg_read(b, addr, 2, 0x10, v, 1 + esize) < 0)
		return -1;
	sz = v[0] & 0x7f;
	if(sz > max - 1)
		return -1;
	if(sz > esize){
		rc = i2c_seq_read_cont(b, addr, v + 1 + esize, sz - esize);
		if(rc < 0)
			return -1;
	}
	*size = 1 + sz;
	return 0;
}

int
i2c_seq_reg_read(I2cBus *b, int addr, unsigned char r0, unsigned char r1,
	unsigned char *v, int n)
{
	int i, rc;

	if(i2c_seq_start(b, addr, 0) < 0)
		return -1;
	if(i2c_seq_write(b, r0, 0) < 0)
		return -1;
	if(i2c_seq_write(b, r1, 0) < 0)
		return -1;
	if(i2c_seq_start(b, addr, 1) < 0)
		return -2;
	for(i = 0; i < n; i++){
		rc = i2c_seq_read(b, &v[i], i == n - 1);
		if(rc < 0)
			return rc;
	}
	return 0;
}
