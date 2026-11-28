/*
 * lklboot -- M1 probe: start LKL inside a Harvey process, print the Linux
 * banner, then shut the kernel down again.
 *
 * No devices are attached yet.  The point is to prove the host layer, the
 * kernel init path through /init, and a clean shutdown.
 *
 * Diagnostics are written to a file by default: writing to the Harvey
 * console from many host threads at once can wedge the console driver.
 */
#include <u.h>
#include <libc.h>
#include <lkl/asm/host_ops.h>
#include <lkl/asm/unistd.h>
#include "lklfamily.h"
#include <rockchip/rk356x.h>

char	*lklsrvname = "lkl";

extern struct lkl_host_operations lkl_harvey_ops;

extern int	lkl_init(struct lkl_host_operations*);
extern int	lkl_start_kernel(const char *fmt, ...);
extern void	lkl_set_dtb(void*, unsigned long);
extern long	lkl_sys_halt(void);
extern void	lkl_cleanup(void);
extern void	lklhost_setout(int);
extern int	wifiscan(void);
extern void	lklhost_debug(int);
extern void	lklhost_selftest(void);
extern int	lklhost_mapdev(char*, u64*, u64*);
extern int	lklhost_iomem(u64, void*, int, int);
extern int	lklhost_irqthread(char*, int);
extern int	lklhost_irqthread_wait(char*, int, char*);
extern int	lklhost_irqline(int, int);
extern void	lklhost_raminit(unsigned long);
extern int	lkl_printf(const char*, ...);
extern void	usbservice(void);

#define say(s) lkl_printf("%s", s)

/*
 * The self-test is the payload of LKL's own tests/boot (getpid, nanosleep),
 * run against our host layer instead of liblkl's.  A nanosleep only works
 * if the host arms the clockevent and the idle path can stop and restart
 * the tick, which is exactly the part that was broken.
 */
typedef struct Lkltimespec Lkltimespec;
struct Lkltimespec {
	long long	sec;
	long long	nsec;
};

extern long	lkl_syscall(long, long*);

static long
lklsleep(long long sec, long long nsec)
{
	Lkltimespec ts;
	long p[6];

	ts.sec = sec;
	ts.nsec = nsec;
	/*
	 * aarch64 is 64-bit, so the plain nanosleep takes the 64-bit
	 * timespec; the *_time64 numbering exists only for 32-bit hosts.
	 */
	p[0] = (long)&ts;
	p[1] = 0;
	p[2] = 0;
	p[3] = 0;
	p[4] = 0;
	p[5] = 0;
	return lkl_syscall(__lkl__NR_nanosleep, p);
}

static int
selftest(void)
{
	vlong t0, t1, d;
	long r, pid;
	int i, bad;
	long p[6];

	bad = 0;
	memset(p, 0, sizeof p);
	pid = lkl_syscall(__lkl__NR_getpid, p);
	lkl_printf("selftest: getpid %ld\n", pid);
	if(pid <= 0)
		bad++;

	for(i = 0; i < 3; i++){
		long long sn = i == 0 ? 1*1000*1000 : (i == 1 ? 10*1000*1000 : 87*1000*1000);
		t0 = nsec();
		r = lklsleep(0, sn);
		t1 = nsec();
		d = (t1 - t0) / 1000000;
		lkl_printf("selftest: nanosleep %d (%lldns) ret=%ld %lldms\n", i, sn, r, d);
		if(r < 0 || d < sn / 1000000 || d > 3000)
			bad++;
	}
	/*
	 * Long enough for NO_HZ_IDLE to stop the tick: the guest programs
	 * KTIME_MAX, the delta a naive host cannot represent.  This is the
	 * case that used to turn into a permanent IRQ storm.
	 */
	t0 = nsec();
	r = lklsleep(1, 200*1000*1000);
	t1 = nsec();
	d = (t1 - t0) / 1000000;
	lkl_printf("selftest: idle sleep ret=%ld %lldms\n", r, d);
	if(r < 0 || d < 1100 || d > 4000)
		bad++;

	/* The tick has to come back afterwards. */
	t0 = nsec();
	r = lklsleep(0, 50*1000*1000);
	t1 = nsec();
	d = (t1 - t0) / 1000000;
	lkl_printf("selftest: resume sleep ret=%ld %lldms\n", r, d);
	if(r < 0 || d < 30 || d > 1500)
		bad++;

	lkl_printf("selftest: %s\n", bad ? "FAIL" : "PASS");
	return bad;
}

static void
probe(char *node)
{
	char path[80], buf[64];
	u64 base, size;
	uchar ver[2];
	int fd;

	/* the claim lasts while its file is open: keep it */
	snprint(path, sizeof path, "#P/%s/claim", node);
	if((fd = open(path, OWRITE)) < 0)
		lkl_printf("probe: claim %s: %r\n", node);
	else if(write(fd, "lkld", 4) != 4)
		lkl_printf("probe: claim %s: %r\n", node);
	if(lklhost_mapdev(node, &base, &size) < 0){
		lkl_printf("probe: map %s: %r\n", node);
		return;
	}
	lkl_printf("probe: %s reg %#llux size %#llux\n", node, base, size);
	if(lklhost_iomem(base + 0xfe, ver, 2, 0) == 0)
		lkl_printf("probe: SDHCI version %x.%x\n", ver[1], ver[0]);
	else
		lkl_printf("probe: read version failed\n");
}

/*
 * Claim the eMMC node and map its register window into the shared mmio[]
 * table.  The embedded DTB carries the same reg address, so when
 * sdhci-of-dwcmshc ioremaps its resource through lkl_ops->ioremap() it
 * lands on this window.
 */
static int
nodeirqfile(char *node, char *file)
{
	char path[80], buf[32];
	int fd, n;

	snprint(path, sizeof path, "#P/%s/%s", node, file);
	if((fd = open(path, OREAD)) < 0)
		return -1;
	n = read(fd, buf, sizeof buf - 1);
	close(fd);
	if(n <= 0)
		return -1;
	buf[n] = 0;
	return atoi(buf);
}

static int
nodeirq(char *node)
{
	return nodeirqfile(node, "irq");
}

/*
 * The eMMC pins share the RK3566 flash group with the FSPI controller, and
 * Harvey's sfcs driver remuxes GPIO1_C7 from eMMC RSTn to FSPI CS1 at
 * startup -- which holds the card in reset: CMD0 (no response needed)
 * completes while CMD1 times out.  The native emmc.c driver restores the
 * mux itself; the guest has no pinctrl for this trimmed DT, so do it here,
 * with the same pin list from the board DTS.
 */
static int claimdevice(char*, int);

static void
emmcpins(void)
{
	static struct { int bank, pin, func; } pins[] = {
		{1, 0x0c, 1}, {1, 0x0d, 1}, {1, 0x0e, 1}, {1, 0x0f, 1},
		{1, 0x10, 1}, {1, 0x11, 1}, {1, 0x12, 1}, {1, 0x13, 1},
		{1, 0x14, 1}, {1, 0x15, 1}, {1, 0x16, 1}, {1, 0x17, 1},
		{0, 0x07, 1},	/* flash_volsel */
	};
	u64 grf, grfsz, pmu, pmusz, base;
	u32 v, mask;
	int i, off, shift;

	if(claimdevice("syscon@fdc60000", 1) < 0 ||
	   lklhost_mapdev("syscon@fdc60000", &grf, &grfsz) < 0){
		lkl_printf("lklboot: emmc pinmux: no grf\n");
		return;
	}
	if(claimdevice("syscon@fdc20000", 1) < 0 ||
	   lklhost_mapdev("syscon@fdc20000", &pmu, &pmusz) < 0){
		lkl_printf("lklboot: emmc pinmux: no pmugrf\n");
		return;
	}
	for(i = 0; i < (int)nelem(pins); i++){
		base = pins[i].bank == 0 ? pmu : grf;
		off = RK_IOMUX_REG(pins[i].bank, pins[i].pin);
		shift = RK_IOMUX_SHIFT(pins[i].pin);
		mask = 0xfu << shift;
		v = (mask << 16) | ((u32)(pins[i].func & 0xf) << shift);
		lklhost_iomem(base + off, &v, 4, 1);
	}
	/*
	 * The board's eMMC pinctrl is more than the mux: D0-D7, CMD and CLK
	 * are pcfg_pull_up_drv_level_2 (bias-pull-up, drive-strength <2>),
	 * the strobe and RSTn pcfg_pull_none.  A normal boot's pinctrl
	 * applies these; the trimmed guest DT has none.  Register layout and
	 * encodings from pinctrl-rockchip.c: GRF pull at 0x80 + (pin/8)*4
	 * with 2 bits per pin.  The rk3568 pin banks keep the default
	 * encoding (PIN_BANK_IOMUX_FLAGS leaves pull_type zero), so
	 * rockchip_pull_list[PULL_TYPE_IO_DEFAULT] applies:
	 * 0 disable, 1 pull-up, 2 pull-down, 3 bus-hold.  Bus-hold (3) is
	 * what a 1.8V-only bank would use for pull-up, and it is what made
	 * HS200 tuning fail: the same register values as a normal boot are
	 * what matter, not the 3.3V/1.8V table.  GRF drive at
	 * 0x200 + (pin/2)*4 with 8 bits per pin, level 2 encoded as
	 * (1 << (2+1)) - 1 = 7 (rockchip_set_drive_perpin, RK3568);
	 * PMUGRF pull at 0x20 with the same layout.
	 */
	{
		static struct { int pin, pull, drv; } cfg[] = {
			{0x0c,1,7}, {0x0d,1,7}, {0x0e,1,7}, {0x0f,1,7},
			{0x10,1,7}, {0x11,1,7}, {0x12,1,7}, {0x13,1,7},
			{0x14,1,7}, {0x15,1,7},		/* CMD, CLK */
			{0x16,0,-1}, {0x17,0,-1},	/* strobe, RSTn */
		};

		for(i = 0; i < (int)nelem(cfg); i++){
			off = 0x80 + (cfg[i].pin / 8) * 4;
			shift = (cfg[i].pin % 8) * 2;
			v = (3u << shift) << 16 | ((u32)cfg[i].pull << shift);
			lklhost_iomem(grf + off, &v, 4, 1);
			if(cfg[i].drv >= 0){
				off = 0x200 + (cfg[i].pin / 2) * 4;
				shift = (cfg[i].pin % 2) * 8;
				v = (0xffu << shift) << 16 |
					((u32)cfg[i].drv << shift);
				lklhost_iomem(grf + off, &v, 4, 1);
			}
		}
		/* flash_volsel GPIO0_A7: pull none */
		off = 0x20 + (0x07 / 8) * 4;
		shift = (0x07 % 8) * 2;
		v = (3u << shift) << 16;
		lklhost_iomem(pmu + off, &v, 4, 1);
	}
	{
		u32 g[10];

		lklhost_iomem(grf + 0x0c, &g[0], 4, 0);
		lklhost_iomem(grf + 0x10, &g[1], 4, 0);
		lklhost_iomem(grf + 0x14, &g[2], 4, 0);
		lklhost_iomem(grf + 0x84, &g[3], 4, 0);
		lklhost_iomem(grf + 0x88, &g[4], 4, 0);
		lklhost_iomem(grf + 0x8c, &g[5], 4, 0);
		lklhost_iomem(grf + 0x200, &g[6], 4, 0);
		lklhost_iomem(grf + 0x204, &g[7], 4, 0);
		lklhost_iomem(grf + 0x218, &g[8], 4, 0);
		lklhost_iomem(grf + 0x21c, &g[9], 4, 0);
		lkl_printf("lklboot: emmc grf: iomux %#ux %#ux %#ux "
			   "pull %#ux %#ux %#ux drive %#ux %#ux %#ux %#ux\n",
			   g[0], g[1], g[2], g[3], g[4], g[5],
			   g[6], g[7], g[8], g[9]);
	}
	lkl_printf("lklboot: emmc pinmux restored (mux+pull+drive)\n");
}

/*
 * The eMMC controller's card clock comes from the CRU, outside the
 * controller's register block.  Boot-critical clocks stay native: release
 * the controller resets and put cclk_emmc on the oscillator-derived
 * identify clock (parent 5), which is what the working vendor sequence
 * uses.  The LKL driver divides it further for 400 kHz.
 */
static int claimdevice(char*, int);

static void
setemmcclock(void)
{
	char *node = "clock-controller@fdd20000";
	u64 base, size;
	u32 v;

	/* the CRU serves every block on the SoC: claimed shared */
	if(claimdevice(node, 1) < 0 || lklhost_mapdev(node, &base, &size) < 0){
		lkl_printf("lklboot: map %s: %r\n", node);
		return;
	}
	/*
	 * The controller has five CRU resets (SRST_A/H/B/C/T_EMMC) in
	 * SOFTRST_CON(7) bits 5-9.  U-Boot leaves them asserted when it
	 * boots over the network; the register block still answers, but
	 * the card interface is held in reset and no command completes.
	 */
	v = (0x3e0u<<16) | 0;
	lklhost_iomem(base + 0x41c, &v, 4, 1);
	/*
	 * Card clock: parent 5 is clk_osc0_div_375k, which is what the
	 * driver's clk_set_rate(cclk_emmc, 375000) selects in a normal
	 * boot -- and what the guest's CRU clock driver will select again
	 * once sdhci asks.  cclk_emmc has no divider of its own, so the
	 * card clock IS the parent: 375 kHz here, 200 MHz after the switch
	 * to gpll_200m for HS200.  Its own divider is CLKSEL_CON(82) bits
	 * 8-13: 24 MHz / 32 = 750 kHz, halved to 375 kHz by the fixed /2.
	 */
	v = (0x3fu<<8)<<16 | (0x1fu<<8);
	lklhost_iomem(base + 0x248, &v, 4, 1);
	v = (1u<<15)<<16 | 0;
	lklhost_iomem(base + 0x38c, &v, 4, 1);
	v = (7u<<12)<<16 | (5u<<12);
	lklhost_iomem(base + 0x170, &v, 4, 1);
	v = (1u<<8)<<16 | 0;		/* enable the clock gate */
	lklhost_iomem(base + 0x324, &v, 4, 1);
	{
		u32 sr, sel, gate;

		sr = sel = gate = 0;
		lklhost_iomem(base + 0x41c, &sr, 4, 0);
		lklhost_iomem(base + 0x170, &sel, 4, 0);
		lklhost_iomem(base + 0x324, &gate, 4, 0);
		lkl_printf("lklboot: cru 375k resets %#ux sel %#ux gate %#ux\n",
			   sr, sel, gate);
	}
}

static int
findfamily(char *name)
{
	int i;

	for(i = 0; i < nlklfamilies; i++)
		if(strcmp(lklfamilies[i].name, name) == 0)
			return i;
	return -1;
}

static Dtb*
finddtb(char *name)
{
	int i;

	for(i = 0; i < nlkldtbs; i++)
		if(strcmp(lkldtbs[i].name, name) == 0)
			return &lkldtbs[i];
	return nil;
}

/*
 * A family's device: "<node>", or "<node>+" for one another family
 * drives too (lkl-families.json), claimed shared.  Strips the mark.
 */
static int
nodeshared(char *node)
{
	int n;

	n = strlen(node);
	if(n > 0 && node[n-1] == '+'){
		node[n-1] = 0;
		return 1;
	}
	return 0;
}

/*
 * Claim a #P device: #P maps a window only for its claim's holder.  The
 * claim lasts while its file is open, so it is kept for the guest's life.
 * Shared for a block other drivers touch too: one the family marks, or a
 * SoC-wide block (the clock and reset unit, a GRF, a GPIO bank).
 */
static int
claimdevice(char *node, int shared)
{
	char path[96], class[32], *who;
	int fd, n;

	snprint(path, sizeof path, "#P/%s/class", node);
	if((fd = open(path, OREAD)) >= 0){
		n = read(fd, class, sizeof class - 1);
		close(fd);
		class[n > 0 ? n : 0] = 0;
		if(strncmp(class, "cru", 3) == 0 || strncmp(class, "grf", 3) == 0 ||
		   strncmp(class, "gpio", 4) == 0)
			shared = 1;
	}
	snprint(path, sizeof path, "#P/%s/claim", node);
	if((fd = open(path, OWRITE)) < 0){
		lkl_printf("lklboot: claim %s: %r\n", node);
		return -1;
	}
	who = shared ? "lkld shared" : "lkld";
	if(write(fd, who, strlen(who)) != strlen(who)){
		lkl_printf("lklboot: claim %s: %r\n", node);
		close(fd);
		return -1;
	}
	return 0;
}

/*
 * Claim and map one #P device window.  Every driver's ioremap() resolves
 * through lklhost_mapdev()'s mmio[] table, so the family manifest lists
 * every window its drivers touch, not only the controller.
 */
static int
mapdevice(char *node, int shared)
{
	u64 base, size;

	/*
	 * A compound-device ancestor claim covers its subtree, so claiming
	 * a child node (e.g. dwc3@4e00000 after ssusb@4e00000) is refused
	 * even by the same owner.  Still attempt lklhost_mapdev(): the
	 * kernel's pnpholds() allows mapping iff we hold node or an ancestor.
	 */
	claimdevice(node, shared);
	if(lklhost_mapdev(node, &base, &size) < 0){
		lkl_printf("lklboot: map %s: %r\n", node);
		return -1;
	}
	lkl_printf("lklboot: %s reg %#llux size %#llux\n", node, base, size);
	return 0;
}

static int
mapfamily(Family *f)
{
	char devs[512], *p, *q;
	int bad;

	snprint(devs, sizeof devs, "%s", f->devices);
	bad = 0;
	for(p = devs; *p != 0; p = q){
		while(*p == ' ')
			p++;
		if(*p == 0)
			break;
		for(q = p; *q != 0 && *q != ' '; q++)
			;
		if(*q != 0)
			*q++ = 0;
		if(mapdevice(p, nodeshared(p)) < 0){
			if(strcmp(p, "dwc3@4e00000") == 0 ||
			   strcmp(f->name, "bengal_usb") != 0)
				bad = 1;
		}
	}
	return bad ? -1 : 0;
}

static void
watchfamily(Family *f)
{
	char devs[512], *p, *q;
	int irq;

	snprint(devs, sizeof devs, "%s", f->devices);
	for(p = devs; *p != 0; p = q){
		while(*p == ' ')
			p++;
		if(*p == 0)
			break;
		for(q = p; *q != 0 && *q != ' '; q++)
			;
		if(*q != 0)
			*q++ = 0;
		nodeshared(p);
		irq = nodeirq(p);
		if(irq > 0){
			if(lklhost_irqthread(p, irq) == 0)
				lkl_printf("lklboot: %s irq %d watched\n", p, irq);
			else
				lkl_printf("lklboot: %s irq %d watch failed\n", p, irq);
		}
		irq = nodeirqfile(p, "irq2");
		if(irq > 0){
			if(lklhost_irqthread_wait(p, irq, "wait2") == 0)
				lkl_printf("lklboot: %s irq2 %d watched\n", p, irq);
			else
				lkl_printf("lklboot: %s irq2 %d watch failed\n", p, irq);
		}
	}
	/* Bengal Hexagon DSP + WCN3990 extra GIC SPIs via #P/irq/<intid>. */
	if(strcmp(f->name, "bengal_usb") == 0){
		static int dsp_edge_irqs[] = {
			226,		/* RPM:  GLINK (194) */
			293, 295, 297,	/* CDSP: GLINK (261), SMP2P (263), WDOG (265) */
			309, 311, 314,	/* ADSP: GLINK (277), SMP2P (279), WDOG (282) */
			100, 102, 339,	/* MPSS: GLINK (68),  SMP2P (70),  WDOG (307) */
			242,		/* CAMSS: TFE_CSID0 (SPI 210, edge rising) */
		};
		int i;

		for(i = 0; i < (int)nelem(dsp_edge_irqs); i++){
			if(lklhost_irqline(dsp_edge_irqs[i], 1) == 0)
				lkl_printf("lklboot: irq %de watched\n", dsp_edge_irqs[i]);
			else
				lkl_printf("lklboot: irq %de watch failed\n", dsp_edge_irqs[i]);
		}
		/*
		 * qcom_glink_rpm probes during lkl_start_kernel() before
		 * watchfamily() opens #P/irq/226e, so RPM's initial
		 * VERSION_ACK edge is missed while the reply sits in
		 * rpm_msg_ram's RX FIFO.  Kick IRQ 226 once to drain it.
		 */
		{
			extern int lkl_trigger_irq(int);
			lkl_trigger_irq(226);
		}
		/* WCN3990 Wi-Fi Copy Engine IRQs (SPI 358..369 -> INTID 390..401, level). */
		for(i = 390; i <= 401; i++){
			if(lklhost_irqline(i, 0) == 0)
				lkl_printf("lklboot: irq %d watched\n", i);
			else
				lkl_printf("lklboot: irq %d watch failed\n", i);
		}
		/* Qualcomm IPA v4.2 IRQs (SPI 257 -> 289, SPI 259 -> 291, level). */
		if(lklhost_irqline(289, 0) == 0)
			lkl_printf("lklboot: irq 289 (ipa) watched\n");
		if(lklhost_irqline(291, 0) == 0)
			lkl_printf("lklboot: irq 291 (gsi) watched\n");
	}
}

/*
 * UWE5622 native handoff.  The guest owns the DW MSHC controller, but the
 * CRU gates/mux, the SDIO pinmux and the module's power/reset lines stay
 * native.  sclk_sdmmc1 is set to cpll_100m (the DT declares ciu fixed at
 * 100 MHz); the controller divides it down to the card clock.
 */
static u64
wcnmap(char *node)
{
	u64 base, size;

	/* CRU, pinmux and GRF blocks other drivers use too: shared */
	if(claimdevice(node, 1) < 0 || lklhost_mapdev(node, &base, &size) < 0){
		lkl_printf("lklboot: map %s: %r\n", node);
		return ~0ULL;
	}
	return base;
}

static u32
wcnrd(u64 base, u32 off)
{
	u32 v = 0;

	lklhost_iomem(base + off, &v, 4, 0);
	return v;
}

static void
wcnwr(u64 base, u32 off, u32 v)
{
	lklhost_iomem(base + off, &v, 4, 1);
}

static void
setwcnpower(void)
{
	u64 cru, pmugrf, sysgrf, gpio0, gpio2;
	u32 v;

	cru = wcnmap("clock-controller@fdd20000");
	pmugrf = wcnmap("syscon@fdc20000");
	sysgrf = wcnmap("syscon@fdc60000");
	gpio0 = wcnmap("gpio@fdd60000");
	gpio2 = wcnmap("gpio@fe750000");
	if(cru == ~0ULL || pmugrf == ~0ULL || sysgrf == ~0ULL ||
	   gpio0 == ~0ULL || gpio2 == ~0ULL)
		return;

	/*
	 * hclk_sdmmc1/clk_sdmmc1 gates (0 enables), sclk_sdmmc1 mux =
	 * cpll_100m (field 12-14, hiword mask, so 0x7<<28 | 3<<12).
	 */
	wcnwr(cru, 0x33c, 0x000c0000);
	wcnwr(cru, 0x178, 0x70003000);

	/* sdmmc1 pins: A3..A7 and B0, function 1. */
	wcnwr(sysgrf, 0x20, 0xf0001000);
	wcnwr(sysgrf, 0x24, 0xffff1111);
	wcnwr(sysgrf, 0x28, 0x000f0001);

	/* WL_REG_ON (GPIO0_D3) and BT_REG_ON (GPIO2_B7) become GPIOs. */
	wcnwr(pmugrf, 0x18, 0xf0000000);
	wcnwr(sysgrf, 0x2c, 0xf0000000);

	/*
	 * GPIO v2 writes carry a write-enable mask in the upper 16 bits:
	 * a bit is updated when both its mask bit and value bit are set.
	 * GPIO0_D3 is pin 27 (DR_H 0x04, DDR_H 0x0c, bit 11) and
	 * GPIO2_B7 is pin 15 (DR_L 0x00, DDR_L 0x08, bit 15).
	 */
	wcnwr(gpio0, 0x0c, (1u<<(16+11)) | (1u<<11));
	wcnwr(gpio2, 0x08, (1u<<(16+15)) | (1u<<15));

	/* Drive WL_REG_ON low, then high; BT_REG_ON high. */
	wcnwr(gpio0, 0x04, 1u<<(16+11));
	sleep(10);
	wcnwr(gpio0, 0x04, (1u<<(16+11)) | (1u<<11));
	wcnwr(gpio2, 0x00, (1u<<(16+15)) | (1u<<15));
	sleep(200);

	lkl_printf("lklboot: wcn cru33c %#ux cru178 %#ux grf20 %#ux "
		   "grf24 %#ux grf28 %#ux grf2c %#ux pmugrf18 %#ux "
		   "gpio0 ddr %#ux dr %#ux gpio2 ddr %#ux dr %#ux\n",
		   wcnrd(cru, 0x33c), wcnrd(cru, 0x178),
		   wcnrd(sysgrf, 0x20), wcnrd(sysgrf, 0x24),
		   wcnrd(sysgrf, 0x28), wcnrd(sysgrf, 0x2c),
		   wcnrd(pmugrf, 0x18), wcnrd(gpio0, 0x0c),
		   wcnrd(gpio0, 0x04), wcnrd(gpio2, 0x08),
		   wcnrd(gpio2, 0x00));
}

static void
emmcdump(char *when)
{
	static const int offs[] = {0x24, 0x28, 0x2c, 0x30, 0x800, 0x804, 0x808,
				   0x80c, 0x840, 0x844};
	int fd, k;
	u32 v;

	if((fd = open("#P/mmc@fe310000/regs", OREAD)) < 0){
		lkl_printf("lklboot: emmc dump (%s): %r\n", when);
		return;
	}
	lkl_printf("lklboot: emmc dump (%s):", when);
	for(k = 0; k < (int)nelem(offs); k++){
		v = 0;
		pread(fd, &v, 4, offs[k]);
		lkl_printf(" %#x=%#ux", offs[k], v);
	}
	lkl_printf("\n");
	close(fd);
}

static void
guestirqs(char *when)
{
	long p[6], fd, n;
	char buf[1024];

	p[0] = -100;			/* AT_FDCWD */
	p[1] = (long)"/proc/interrupts";
	p[2] = 0;			/* O_RDONLY */
	p[3] = 0;
	fd = lkl_syscall(__lkl__NR_openat, p);
	if(fd < 0){
		lkl_printf("lklboot: emmc: no /proc/interrupts (%s)\n", when);
		return;
	}
	p[0] = fd;
	p[1] = (long)buf;
	p[2] = sizeof buf - 1;
	n = lkl_syscall(__lkl__NR_read, p);
	p[0] = fd;
	lkl_syscall(__lkl__NR_close, p);
	if(n > 0){
		buf[n] = 0;
		lkl_printf("lklboot: guest interrupts (%s):\n%s\n", when, buf);
	}
}


/*
 * Mount one of the card's partitions read-only in the guest, so the 9P
 * export presents it as a directory tree rather than a block file.  The
 * data on the card is not ours to change: read-only, and ext4 gets
 * "noload" so a dirty journal is never replayed back onto it.
 */
static void
emmcpartmount(int idx)
{
	static unsigned char sb[4096];
	char dev[32], mnt[32], *fstype, *data;
	long p[6], fd;
	int n;

	snprint(dev, sizeof dev, "/dev/mmcblk0p%d", idx);
	snprint(mnt, sizeof mnt, "/mnt/p%d", idx);

	p[0] = -100;			/* AT_FDCWD */
	p[1] = (long)dev;
	p[2] = 0;			/* O_RDONLY */
	p[3] = 0;
	fd = lkl_syscall(__lkl__NR_openat, p);
	if(fd < 0){
		lkl_printf("lklboot: emmc: %s: %r\n", dev);
		return;
	}
	p[0] = fd;
	p[1] = (long)sb;
	p[2] = sizeof sb;
	n = lkl_syscall(__lkl__NR_read, p);
	p[0] = fd;
	lkl_syscall(__lkl__NR_close, p);
	if(n < (long)sizeof sb){
		lkl_printf("lklboot: emmc: %s: only %d bytes\n", dev, n);
		return;
	}

	data = nil;
	if(sb[0x438] == 0x53 && sb[0x439] == 0xef){
		fstype = "ext4";
		data = "noload";
	}else if(sb[0] == 'X' && sb[1] == 'F' && sb[2] == 'S' && sb[3] == 'B')
		fstype = "xfs";
	else if(sb[0x10040] == '_' && sb[0x10041] == 'B' &&
		sb[0x10042] == 'H' && sb[0x10043] == 'R')
		fstype = "btrfs";
	else if(sb[0x400] == 0x10 && sb[0x401] == 0x20 &&
		sb[0x402] == 0xf5 && sb[0x403] == 0xf2)
		fstype = "f2fs";
	else if(sb[0x52] == 'F' && sb[0x53] == 'A' && sb[0x54] == 'T')
		fstype = "vfat";
	else{
		lkl_printf("lklboot: emmc: %s: unknown filesystem: "
			   "%02ux %02ux %02ux %02ux | 0x36 %02ux %02ux %02ux | "
			   "0x52 %02ux %02ux %02ux | 0x400 %02ux %02ux %02ux %02ux | "
			   "0x438 %02ux %02ux\n",
			   dev, sb[0], sb[1], sb[2], sb[3],
			   sb[0x36], sb[0x37], sb[0x38], sb[0x52], sb[0x53],
			   sb[0x54], sb[0x400], sb[0x401], sb[0x402],
			   sb[0x403], sb[0x438], sb[0x439]);
		return;
	}

	p[0] = -100;			/* AT_FDCWD */
	p[1] = (long)"/mnt";
	p[2] = 0755;
	lkl_syscall(__lkl__NR_mkdirat, p);
	p[1] = (long)mnt;
	lkl_syscall(__lkl__NR_mkdirat, p);

	p[0] = (long)dev;
	p[1] = (long)mnt;
	p[2] = (long)fstype;
	p[3] = 1;			/* MS_RDONLY */
	p[4] = (long)data;
	n = lkl_syscall(__lkl__NR_mount, p);
	lkl_printf("lklboot: emmc: mount %s on %s (%s, ro) -> %d\n",
		   dev, mnt, fstype, n);
}

/*
 * The eMMC card is probed from a workqueue after the kernel is up,
 and
 * the guest kernel only runs while a host thread is inside it: the old
 * "sleep forever" left mmc_rescan without a CPU, so the card was never
 * detected and /srv/lkl never appeared.  Sleep inside the guest in short
 * steps (each call gives the scheduler its CPU) and poll for the block
 * device; then export the namespace so Harvey can reach it.
 */
static void
emmcservice(void)
{
	extern void lkl9p_start(char*);
	extern void lklmkblocknodes(void);
	long ts[2], p[6], r;
	int i, up;

	ts[0] = 0;
	ts[1] = 50 * 1000 * 1000L;	/* 50 ms */
	up = 0;
	/*
	 * Without devtmpfs /dev/mmcblk0 does not appear by itself: the node
	 * is made by hand from sysfs, and the service below waits for it.
	 * Build it before the wait, otherwise the wait can never succeed.
	 */
	lklmkblocknodes();
	{
		/* If the guest's nanosleep returns immediately its clockevent
		 * is dead, and with it every delayed work (mmc_rescan, the
		 * card retry) -- which is exactly a frozen controller. */
		vlong t0 = nsec();

		/* fall through to the loop, timed below */
		p[0] = (long)ts;
		p[1] = 0;
		lkl_syscall(__lkl__NR_nanosleep, p);
		lkl_printf("lklboot: emmc: one 50 ms guest sleep took %lld ms\n",
			   (nsec() - t0) / 1000000);
	}
	for(i = 0; i < 400 && !up; i++){
		p[0] = (long)ts;
		p[1] = 0;
		lkl_syscall(__lkl__NR_nanosleep, p);
		p[0] = -100;			/* AT_FDCWD */
		p[1] = (long)"/dev/mmcblk0";
		p[2] = 0;			/* O_RDONLY */
		p[3] = 0;
		r = lkl_syscall(__lkl__NR_openat, p);
		if(r >= 0){
			static unsigned char sec[512];
			static unsigned char iobuf[262144];
			vlong t0;
			long n, total;
			int k;

			p[0] = r;
			p[1] = (long)sec;
			p[2] = sizeof sec;
			n = lkl_syscall(__lkl__NR_read, p);
			lkl_printf("lklboot: emmc: /dev/mmcblk0 up after %d ms\n",
				   i * 50);
			if(n == (long)sizeof sec)
				lkl_printf("lklboot: emmc: sector 0 sig %#x "
					   "part types %#x %#x\n",
					   (sec[510] << 8) | sec[511],
					   sec[446 + 4], sec[446 + 16 + 4]);
			else if(n >= 0)
				lkl_printf("lklboot: emmc: sector 0 read %ld bytes\n",
					   n);
			else
				lkl_printf("lklboot: emmc: sector 0 read error %ld\n",
					   n);
			/* What the negotiated mode is actually worth: 8 MiB
			 * in 256 KiB reads, timed with the host clock. */
			total = 0;
			t0 = nsec();
			for(k = 0; k < 32; k++){
				p[0] = r;
				p[1] = (long)iobuf;
				p[2] = sizeof iobuf;
				n = lkl_syscall(__lkl__NR_read, p);
				if(n <= 0)
					break;
				total += n;
			}
			t0 = nsec() - t0;
			if(total > 0 && t0 > 0)
				lkl_printf("lklboot: emmc: %ld KiB in %lld ms "
					   "(%lld KiB/s)\n", total/1024,
					   t0/1000000,
					   (total/1024)*1000000000LL/t0);
			/*
			 * Mount what the partition table advertises, so the
			 * 9P export carries directories and not only block
			 * devices.
			 */
			for(k = 1; k <= 4; k++){
				unsigned char *e = &sec[446 + 16*(k-1)];
				u32 start, nsec;

				if(e[4] == 0)
					continue;
				start = e[8] | (e[9]<<8) | (e[10]<<16) | ((u32)e[11]<<24);
				nsec = e[12] | (e[13]<<8) | (e[14]<<16) | ((u32)e[15]<<24);
				lkl_printf("lklboot: emmc: p%d type %#ux start %lud "
					   "sectors %lud (%lud MiB)\n", k, e[4],
					   start, nsec, (u64)nsec/2048);
				emmcpartmount(k);
			}
			p[0] = r;
			lkl_syscall(__lkl__NR_close, p);
			up = 1;
			break;
		}
		if(i > 0 && (i % 20) == 0){
			u32 ps, pw, cl, is;

			ps = pw = cl = is = 0;
			{
				int dfd = open("#P/mmc@fe310000/regs", OREAD);

				if(dfd >= 0){
					pread(dfd, &ps, 4, 0x24);
					pread(dfd, &pw, 4, 0x28);
					pread(dfd, &cl, 4, 0x2c);
					pread(dfd, &is, 4, 0x30);
					close(dfd);
				}
			}
			lkl_printf("lklboot: emmc t=%dms ps %#ux pw %#ux clk %#ux int %#ux\n",
				   i * 50, ps, pw, cl, is);
		}
	}
	if(!up){
		int fd, k;

		emmcdump("after guest");
		guestirqs("now");

		lkl_printf("lklboot: emmc: no /dev/mmcblk0 after %d ms\n",
			   i * 50);
		/* Controller state: Present State, Power, Clock, Int Status,
		 * Int Enable, Error Status.  Present State bit 16 is
		 * CARD_INSERTED and bit 0 CMD_INHIBIT; a Clock value without
		 * bit 2 means the SD clock never came on. */
		if((fd = open("#P/mmc@fe310000/regs", OREAD)) >= 0){
			u32 v;

			for(k = 0; k < 6; k++){
				if(pread(fd, &v, 4, 0x24 + k*4) == 4)
					lkl_printf("lklboot: emmc reg %#x %#ux\n",
						   0x24 + k*4, v);
			}
			close(fd);
		}
	}
	lkl9p_start(lklsrvname);
	for(;;)
		sleep(1000);
}

/*
 * The GPU's driver (panfrost) is a DRM device: it probes during the
 * guest's initcalls and then only runs when something submits work, so
 * the family just keeps the guest kernel's threads scheduled.
 */
static void
gpuservice(void)
{
	long ts[2], p[6];

	ts[0] = 0;
	ts[1] = 500 * 1000 * 1000L;
	lkl_printf("lklboot: gpu: guest up, idling\n");
	for(;;){
		p[0] = (long)ts;
		p[1] = 0;
		lkl_syscall(__lkl__NR_nanosleep, p);
	}
}

static void
wifiservice(void)
{
	/* The guest driver owns the bus; keep the process (and kernel) up. */
	for(;;)
		sleep(1000);
}

static void
setupfamily(Family *f)
{
	switch(f->setup){
	case FamEmmc:
		emmcpins();
		setemmcclock();
		break;
	case FamUsb:
		/*
		 * The USB PHYs and PD_PIPE are still native responsibilities;
		 * the vendor dwc3-rockchip glue is not in the 6.12 tree.
		 */
		lkl_printf("lklboot: usb family: native PHY handoff assumed\n");
		break;
	case FamWifi:
		setwcnpower();
		break;
	case FamGpu:
		/*
		 * Nothing to do: rk3566gpuprobe() powered PD_GPU and enabled
		 * the SCMI clock, and the guest only opens the CRU bus gate.
		 */
		lkl_printf("lklboot: gpu family: domain and clock come from the host\n");
		break;
	default:
		break;
	}
}

extern void	lklhost_run_shared(void (*)(void*), void*);

typedef struct Mainargs Mainargs;
struct Mainargs {
	char	*fname;
	int	nohw;
	int	kerneltest;
	int	scan;
};
static Mainargs mainargs;

static void
runmain(void *arg)
{
	Mainargs *a = arg;
	Family *f;
	Dtb *dtb;
	int famidx;

	famidx = findfamily(a->fname);
	if(famidx < 0){
		fprint(2, "lklboot: no family %s\n", a->fname);
		exits("family");
	}
	f = &lklfamilies[famidx];
	dtb = finddtb(f->dtbname);
	if(dtb == nil){
		fprint(2, "lklboot: no dtb %s\n", f->dtbname);
		exits("dtb");
	}

	lkl_printf("lklboot: family %s (%s), %s\n", f->name, f->program,
		   f->mem);
	/* stderr is the screen: name this instance so a later
	 * "user fault pid N lklboot" line can be attributed. */
	fprint(2, "lklboot: family %s pid %d\n", f->name, getpid());
	lklhost_raminit(f->memsz + 16*1024*1024);
	if(lkl_init(&lkl_harvey_ops) < 0){
		say("lklboot: lkl_init failed\n");
		exits("init");
	}
	say("lklboot: init ok\n");
	setupfamily(f);
	if(!a->nohw && mapfamily(f) < 0){
		say("lklboot: device map failed\n");
		exits("map");
	}
	if(a->nohw)
		say("lklboot: hardware mapping skipped\n");
	if(!a->nohw && f->setup == FamEmmc)
		emmcdump("before guest");
	lkl_set_dtb(dtb->start, dtb->end - dtb->start);
	if(strcmp(f->name, "bengal_ctl") == 0)
		lklsrvname = "lklctl";
	if(lkl_start_kernel("mem=%s%s", f->mem,
	   (f->setup == FamUsb || f->setup == FamEmmc ||
	    f->setup == FamGpu) ? " clk_ignore_unused" : "") < 0){
		say("lklboot: lkl_start_kernel failed\n");
		exits("start");
	}
	say("lklboot: kernel up\n");
	/*
	 * Start forwarding device interrupts now.  lkl_start_kernel() returns
	 * once the guest reaches /init, i.e. after every initcall has run, and
	 * the drivers that need interrupts probe from workqueues (MMC card
	 * detection) or after this point (the WiFi SDIO power-on).
	 */
	if(!a->nohw)
		watchfamily(f);

	/*
	 * The USB family's job starts after the kernel is up: wait for the
	 * Linux input device and translate it to /dev/kbd.  Other families
	 * keep their existing post-boot path.
	 */
	if(f->setup == FamEmmc && !a->kerneltest)
		emmcservice();
	if(f->setup == FamUsb && !a->kerneltest)
		usbservice();
	if(f->setup == FamGpu && !a->kerneltest)
		gpuservice();
	if(f->setup == FamWifi && !a->kerneltest){
		if(a->scan)
			wifiscan();
		wifiservice();
	}

	if(a->kerneltest){
		selftest();
		/*
		 * lkl_sys_halt() runs the reboot syscall and unwinds the
		 * kernel: it stops the idle task, joins the kernel threads
		 * and frees the arena.
		 */
		if(lkl_sys_halt() < 0)
			say("lklboot: halt failed\n");
		lkl_cleanup();
		say("lklboot: halted\n");
		exits(nil);
	}

	/*
	 * A driver server runs until it is stopped.  Halting here would
	 * race device probe workqueues (the mmc block device attaches
	 * asynchronously) against teardown.
	 */
	for(;;)
		sleep(1000);
}

void
main(int argc, char **argv)
{
	int fd, hosttest, kerneltest, console, nohw, background, scan;
	char *fname;

	hosttest = 0;
	kerneltest = 0;
	console = 0;
	nohw = 0;
	background = 0;
	scan = 0;
	fname = "emmc";
	ARGBEGIN{
	case 'd':
		lklhost_debug(1);
		break;
	case 's':
		hosttest = 1;
		break;
	case 't':
		kerneltest = 1;
		break;
	case 'c':
		console = 1;
		break;
	case 'n':
		nohw = 1;
		break;
	case 'b':
		background = 1;
		break;
	case 'w':
		scan = 1;
		break;
	case 'f':
		fname = ARGF();
		break;
	default:
		fprint(2, "usage: lklboot [-b] [-c] [-d] [-f family] [-n] "
			  "[-s] [-t] [-w] [platform-node]\n");
		exits("usage");
	}ARGEND
	/*
	 * A driver family is a service, not a command: detach before any LKL
	 * state exists so the shell that started it gets its prompt back and
	 * the CPU-lock owner is the detached process.  RFNOTEG keeps console
	 * interrupts away from a machine that must keep serving.
	 */
	if(background && rfork(RFPROC|RFNOTEG) != 0)
		exits(nil);
	/*
	 * The guest kernel owns one virtual CPU cooperatively; its
	 * per-CPU state is only valid under that ownership.  Wire this
	 * process (and, by inheritance, every thread it spawns) to a
	 * single physical CPU so guest threads can never execute in
	 * parallel on separate cores while that state is in flux.
	 */
	{
		char ctl[64];
		int cfd;

		snprint(ctl, sizeof ctl, "/proc/%d/ctl", getpid());
		if((cfd = open(ctl, OWRITE)) >= 0){
			write(cfd, "wired 1", 7);
			close(cfd);
		}
	}
	/*
	 * Diagnostics go to /dev/lkllog, a synthetic file backed by a ring
	 * buffer.  Writing to /dev/cons from these threads is not safe: the
	 * console path busy-waits on the UART FIFO with interrupts masked,
	 * so a slow reader parks the machine.  Read the log afterwards with
	 * "cat /dev/lkllog".
	 */
	{
		/*
		 * A path literal in .rodata reaches open() as an empty name on
		 * this port; a stack copy works, and the same trick is used for
		 * the #P paths.
		 */
		char path[32];

		snprint(path, sizeof path, "%s", "/dev/lkllog");
		fd = console ? 2 : open(path, OWRITE);
	}
	if(fd < 0){
		char eb[160];
		int m = snprint(eb, sizeof eb, "lklboot: /dev/lkllog: %r; using console\n");
		write(2, eb, m);
		fd = 1;
	}
	lklhost_setout(fd);
	if(hosttest){
		say("hostselftest: start\n");
		lklhost_selftest();
		say("hostselftest: done\n");
		exits(nil);
	}
	if(argc > 0)
		probe(argv[0]);

	mainargs.fname = fname;
	mainargs.nohw = nohw;
	mainargs.kerneltest = kerneltest;
	mainargs.scan = scan;
	lklhost_run_shared(runmain, &mainargs);
}
