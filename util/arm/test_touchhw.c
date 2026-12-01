#include <stdio.h>
#include <string.h>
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


/*
 * A fake Sprd I2C controller, close enough to the vendor's register contract
 * (i2c-sprd.c:42-78,118-203,205-247) to catch a wrong command sequence:
 *
 *   - CTL bit 0 is INT, CMD bit 7 is BUSY and CMD bit 6 is ACK; they are
 *     different registers, which is the bug this test exists for.
 *   - after a command the controller becomes busy, reports INT when the
 *     transfer completes, and keeps BUSY set for a few more access cycles
 *     (the vendor waits for BUSY before acknowledging the interrupt).
 *   - a CMD write while BUSY is set is dropped, as the controller cannot
 *     accept a new command mid-transfer.
 *   - the received byte lands in CMD[15:8].
 */
enum {
	FCtl = 0x00,
	FCmd = 0x04,

	FCtlInt = 1 << 0,

	FCmdIntAck = 1 << 0,
	FCmdTxAck = 1 << 1,
	FCmdWrite = 1 << 2,
	FCmdRead = 1 << 3,
	FCmdStop = 1 << 4,
	FCmdStart = 1 << 5,
	FCmdAck = 1 << 6,
	FCmdBusy = 1 << 7,
};

enum {
	PNone,
	PAddr,
	PData,
	PRead,
};

typedef struct Fake Fake;
struct Fake {
	unsigned ctl, cmd;
	int pending, busyhold;
	int phase, ncmd, lost;
	int addr, nack, expect;
	unsigned reg16;
	unsigned char rx;
	unsigned char regs[256];
};

static void
fstep(Fake *f)
{
	if(f->pending > 0){
		if(--f->pending == 0){
			f->ctl |= FCtlInt;
			f->cmd &= ~(FCmdStart | FCmdWrite | FCmdRead | FCmdStop |
				FCmdTxAck);
			if(f->nack)
				f->cmd |= FCmdAck;
			else
				f->cmd &= ~FCmdAck;
			if(f->phase == PRead)
				f->cmd = (f->cmd & 0xff) | ((unsigned)f->rx << 8);
			/* BUSY clears three access cycles after INT: the acknowledge write
		 * lands while it is still set and is dropped. */
			f->busyhold = 3;
		}
		return;
	}
	if(f->busyhold > 0 && --f->busyhold == 0)
		f->cmd &= ~FCmdBusy;
}

static unsigned
frd(I2cBus *b, unsigned off)
{
	Fake *f = b->aux;

	fstep(f);
	if(off == FCtl)
		return f->ctl;
	return f->cmd;
}

static void
fwr(I2cBus *b, unsigned off, unsigned v)
{
	Fake *f = b->aux;

	if(off != FCmd)
		return;
	fstep(f);
	if(f->cmd & FCmdBusy){
		f->lost++;
		return;
	}
	if(v & FCmdIntAck){
		f->ctl &= ~FCtlInt;
		return;
	}
	f->cmd = (f->cmd & 0xff00) | (v & 0xff) | FCmdBusy;
	if(!(v & FCmdRead))
		f->cmd = (f->cmd & 0xff) | (v & 0xff00);
	/* A command needs a few access cycles, so a poll issued right after
	 * the previous command can still see that command's INT. */
	f->pending = 4;
	f->ncmd++;
	if(v & FCmdStart){
		f->phase = PAddr;
		f->addr = (v >> 8) >> 1;
		f->nack = f->expect != 0 && f->addr != f->expect;
	} else if(v & FCmdWrite){
		f->reg16 = (f->reg16 << 8) | ((v >> 8) & 0xff);
		f->phase = PData;
		f->cmd = (f->cmd & ~0xff00) | (v & 0xff00);
	} else if(v & FCmdRead){
		f->phase = PRead;
		f->rx = f->regs[f->reg16 & 0xff];
		f->reg16++;	/* the chip's read pointer advances */
	}
}

static void
fdelay(I2cBus *b)
{
	(void)b;
}

/*
 * Drive touch_packet_read against the fake controller.  regs[0x10..] is
 * the chip's EVENT packet buffer; the pointer is 0x0210 after the R0/R1
 * register writes, and the fake auto-increments it per byte.
 */
static void
packetcase(char *name, unsigned char *pkt, int n, int esize, int max,
	int wantrc, int wantsize)
{
	Fake f;
	I2cBus b;
	unsigned char buf[64];
	int rc, size, i;

	memset(&f, 0, sizeof f);
	memset(buf, 0xa5, sizeof buf);
	for(i = 0; i < n && i < (int)sizeof f.regs - 0x10; i++)
		f.regs[0x10 + i] = pkt[i];
	f.expect = 0x48;
	b.rd = frd;
	b.wr = fwr;
	b.delay = fdelay;
	b.aux = &f;
	size = -1;
	rc = touch_packet_read(&b, 0x48, esize, buf, max, &size);
	if((rc == 0) != (wantrc == 0)){
		printf("FAIL %-18s rc %d want %d\n", name, rc, wantrc);
		fails++;
		return;
	}
	if(rc == 0){
		if(size != wantsize){
			printf("FAIL %-18s size %d want %d\n",
				name, size, wantsize);
			fails++;
		}
		for(i = 0; i < wantsize; i++)
			if(buf[i] != pkt[i]){
				printf("FAIL %-18s byte %d %02x want %02x\n",
					name, i, buf[i], pkt[i]);
				fails++;
				break;
			}
	}
	if(f.lost){
		printf("FAIL %-18s lost %d commands\n", name, f.lost);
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

	/*
	 * Full register read: START addr write, R0, R1, repeated START addr
	 * read, one byte, NACK, STOP.  The value must be the byte the slave
	 * returns, not (addr<<1)|1.
	 */
	{
		Fake f;
		I2cBus b;
		unsigned char v;
		int rc;

		memset(&f, 0, sizeof f);
		f.regs[0x21] = 0x5a;
		f.expect = 0x48;
		b.rd = frd;
		b.wr = fwr;
		b.delay = fdelay;
		b.aux = &f;
		rc = i2c_seq_reg_read(&b, 0x48, 0x00, 0x21, &v, 1);
		eq("i2c seq rc", (unsigned)rc, 0);
		eq("i2c seq value", v, 0x5a);
		eq("i2c seq lost writes", (unsigned)f.lost, 0);
		eq("i2c seq commands", (unsigned)f.ncmd, 5);
	}
	/*
	 * Continuation read: mms_i2c_read_next (melfas_mms400.c:111-147) is a
	 * plain read after the packet's first transfer; it must continue at the
	 * pointer the chip left, not restart at a register.
	 */
	{
		Fake f;
		I2cBus b;
		unsigned char v, w[2] = {0, 0};
		int rc;

		memset(&f, 0, sizeof f);
		f.regs[0x21] = 0x5a;
		f.regs[0x22] = 0x5b;
		f.regs[0x23] = 0x5c;
		f.expect = 0x48;
		b.rd = frd;
		b.wr = fwr;
		b.delay = fdelay;
		b.aux = &f;
		rc = i2c_seq_reg_read(&b, 0x48, 0x00, 0x21, &v, 1);
		eq("i2c cont first rc", (unsigned)rc, 0);
		eq("i2c cont first", v, 0x5a);
		rc = i2c_seq_read_cont(&b, 0x48, w, 2);
		eq("i2c cont rc", (unsigned)rc, 0);
		eq("i2c cont 0", w[0], 0x5b);
		eq("i2c cont 1", w[1], 0x5c);
		eq("i2c cont lost writes", (unsigned)f.lost, 0);
	}
	/* A device that does not acknowledge must be reported, not read. */
	{
		Fake f;
		I2cBus b;
		unsigned char v = 0;
		int rc;

		memset(&f, 0, sizeof f);
		f.regs[0x00] = 0x11;
		f.expect = 0x48;
		b.rd = frd;
		b.wr = fwr;
		b.delay = fdelay;
		b.aux = &f;
		rc = i2c_seq_reg_read(&b, 0x20, 0x00, 0x01, &v, 1);
		if(rc == 0){
			printf("FAIL %-18s got rc 0 want nonzero\n", "i2c nack");
			fails++;
		}
		eq("i2c nack value", v, 0);
	}

	/*
	 * Packet framing, exactly what the IRQ bottom half runs: the first
	 * read is 1+esize at R0=2/R1=0x10, and a larger info size continues
	 * with a plain read (the final read deasserts INT).
	 */
	{
		static unsigned char one[] = {
			0x06, 0xc1, 0x20, 0xfe, 0x10, 0x26, 0x72,
		};
		static unsigned char two[] = {
			0x0c, 0xc1, 0x21, 0x23, 0x34, 0x0a, 0x14,
			0xc2, 0x43, 0x45, 0x56, 0x0b, 0x15,
		};
		static unsigned char alert[] = { 0x81, 0x01 };
		static unsigned char big[] = { 0x7f };

		packetcase("pkt one event", one, sizeof one, 6, 64, 0, 7);
		packetcase("pkt two events", two, sizeof two, 6, 64, 0, 13);
		packetcase("pkt alert", alert, sizeof alert, 6, 64, 0, 2);
		packetcase("pkt too big", big, sizeof big, 6, 64, -1, 0);
		packetcase("pkt small buf", one, sizeof one, 6, 4, -1, 0);
	}

	if(fails)
		printf("%d adi/i2c encoding case(s) FAILED\n", fails);
	else
		printf("all adi/i2c encoding cases PASS\n");
	return fails != 0;
}
