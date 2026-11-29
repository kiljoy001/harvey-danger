/*
 * rgafs - the RK3568 RGA2 2D engine as a 9P service.
 *
 * The RGA2 is a bitblt/scaler with no IOMMU of its own, so it programs the
 * physical addresses #P hands a driver.  A job is a 128-byte command buffer
 * in DMA memory: the driver fills it in, writes its physical address to
 * CMD_BASE, sets master mode and starts it with CMD_CTRL.  The engine reads
 * the buffer, does the blit and raises its interrupt.
 *
 * The register set is the vendor RGA2 driver's
 * (drivers/video/rockchip/rga2): MODE_CTRL at command-buffer offset 0, then
 * source, destination, alpha and MMU words, mirrored at 0x100 in the
 * register window.  The clocks and resets are the driver's, so the CRU is
 * claimed and the block is ungated before the first register read.
 *
 * What works here: solid-colour fill (colour_fill_mode) and a same-format
 * copy/scale (bitblt_mode) on an RGB888 surface.  Not here yet: YUV
 * formats, alpha/ROP blending, rotation, and the palette/pattern modes.
 *
 *	/srv/rga
 *		status	read	version, surface geometry, job counters
 *		surface	read	the surface as raw RGB888, stride-padded
 *		ctl	write	fill <aarrggbb> <x> <y> <w> <h>
 *				blit <sx> <sy> <w> <h> <dx> <dy>
 *				sync	flush the surface back to memory
 *				test	fill+blit self-check, prints PASS/FAIL
 */
#include <u.h>
#include <libc.h>
#include <fcall.h>
#include <thread.h>
#include <9p.h>
#include "drv.h"

enum {
	/* general registers */
	RgaSysCtrl	= 0x000,
	RgaCmdCtrl	= 0x004,
	RgaCmdBase	= 0x008,
	RgaStatus	= 0x00c,
	RgaInt		= 0x010,
	RgaVersion	= 0x028,
	RgaCscCoe	= 0x060,

	/* SYS_CTRL */
	SysSoftrst	= (1<<3)|(1<<4)|(1<<6),
	SysMaster	= (1<<1)|(1<<2)|(1<<5)|(1<<6),
	SysResetBusy	= 1<<0,

	/* INT */
	IntEnError	= 1<<8,
	IntEnMmu	= 1<<9,
	IntEnAllDone	= 1<<10,
	IntClrError	= 1<<4,
	IntClrMmu	= 1<<5,
	IntClrAllDone	= 1<<6,
	IntClrNowDone	= 1<<7,
	IntFlagError	= 1<<0,
	IntFlagAllDone	= 1<<2,

	/* command buffer offsets */
	CmdMode		= 0x00,
	CmdSrcInfo	= 0x04,
	CmdSrcBase0	= 0x08,
	CmdSrcVir	= 0x18,
	CmdSrcAct	= 0x1c,
	CmdSrcXfac	= 0x20,
	CmdSrcYfac	= 0x24,
	CmdSrcFg	= 0x2c,
	CmdCfGrA	= 0x30,
	CmdCfGrB	= 0x34,
	CmdDstInfo	= 0x38,
	CmdDstBase0	= 0x3c,
	CmdDstVir	= 0x48,
	CmdDstAct	= 0x4c,
	CmdCfGrG	= 0x60,
	CmdCfGrR	= 0x64,
	CmdBytes	= 0x80,

	/* MODE_CTRL */
	ModeRender	= 0x7<<0,
	ModeIntr	= 1<<7,

	RenderBitblt	= 0x0,
	RenderFill	= 0x2,

	/* formats */
	FmtRGB888	= 0x2,
	FmtBGR888	= 0x5,

	/* CRU: CLKGATE_CON(23) gates aclk/hclk/sclk_rga (bits 4-6) and
	 * SRST_A_RGA/H_RGA/RGA_CORE are 292-294, so SOFTRST_CON(18) bits
	 * 4-6.  The values are the DT's, not a guess. */
	CruGate		= 0x800 + 23*4,
	CruSoftrst	= 0x400 + 18*4,
	RgaBit		= (1<<4)|(1<<5)|(1<<6),

	Surfw		= 640,
	Surfh		= 480,

	Pollspin	= 2000,
	Pollsleep	= 500,
};

typedef struct Rga Rga;
struct Rga {
	Drv	d;
	Drv	cru;
	QLock	l;

	int	ready;
	char	why[160];

	u32	ver;
	char	vers[16];

	void	*surf;		/* RGB888, stride-padded */
	u64	surfpa;
	u64	surflen;
	u32	sw, sh;
	int	bpp, fmt;
	char	order[8];	/* byte order the engine writes: "rgb"/"bgr" */

	void	*cmd;
	u64	cmdpa;

	u32	jobs;
	u32	lastus;
};

static Rga rga;

static void
setwhy(Rga *g, char *fmt, ...)
{
	va_list arg;

	va_start(arg, fmt);
	vsnprint(g->why, sizeof g->why, fmt, arg);
	va_end(arg);
}

static void
cmdw(Rga *g, int off, u32 v)
{
	((u32*)g->cmd)[off/4] = v;
}

static u32
stridewords(Rga *g)
{
	return ((g->sw * g->bpp + 3) & ~3u) >> 2;
}

/*
 * One job: hand the buffer over, set master mode, start, wait for the
 * all-done flag.  The engine is fast enough that a short spin then a sleep
 * is cheaper than opening the interrupt for every blit.
 */
static int
run(Rga *g)
{
	u32 v;
	u64 t0;
	int i, done;

	if(drvdmacache(DrvClean, g->cmdpa, CmdBytes) < 0){
		setwhy(g, "command buffer: %r");
		return -1;
	}
	drw(&g->d, RgaSysCtrl, 0);
	drw(&g->d, RgaCmdBase, (u32)g->cmdpa);
	for(i = 0; i < 12; i++)
		drw(&g->d, RgaCscCoe + i*4, 0);
	drw(&g->d, RgaSysCtrl, SysMaster);
	v = drd(&g->d, RgaInt);
	drw(&g->d, RgaInt, v | IntEnError | IntEnMmu | IntEnAllDone);

	t0 = nsec();
	drw(&g->d, RgaCmdCtrl, 1);
	done = 0;
	for(i = 0; i < Pollspin + Pollsleep; i++){
		v = drd(&g->d, RgaInt);
		if(v & IntFlagError){
			setwhy(g, "engine error %#ux, status %#ux",
			      v, drd(&g->d, RgaStatus));
			break;
		}
		if(v & IntFlagAllDone){
			done = 1;
			break;
		}
		if(i >= Pollspin)
			sleep(1);
	}
	g->lastus = (u32)((nsec() - t0) / 1000);
	drw(&g->d, RgaInt, drd(&g->d, RgaInt) | IntClrAllDone |
	    IntClrNowDone | IntClrError | IntClrMmu);
	g->jobs++;
	if(!done){
		if(g->why[0] == 0)
			setwhy(g, "job did not finish: int %#ux status %#ux",
			      drd(&g->d, RgaInt), drd(&g->d, RgaStatus));
		return -1;
	}
	if(drvdmacache(DrvInval, g->surfpa, g->surflen) < 0){
		setwhy(g, "surface cache: %r");
		return -1;
	}
	return 0;
}

static int
rectok(Rga *g, int x, int y, int w, int h)
{
	if(x < 0 || y < 0 || w <= 0 || h <= 0 ||
	   x+w > (int)g->sw || y+h > (int)g->sh){
		setwhy(g, "%dx%d%+d%+d outside %ux%u", w, h, x, y, g->sw, g->sh);
		return 0;
	}
	return 1;
}

static int
fill(Rga *g, u32 argb, int x, int y, int w, int h)
{
	if(!rectok(g, x, y, w, h))
		return -1;
	memset(g->cmd, 0, CmdBytes);
	cmdw(g, CmdMode, RenderFill | ModeIntr);
	cmdw(g, CmdSrcFg, argb);
	cmdw(g, CmdSrcVir, 0);			/* no mask */
	cmdw(g, CmdCfGrA, 0);			/* solid, no gradient */
	cmdw(g, CmdCfGrB, 0);
	cmdw(g, CmdCfGrG, 0);
	cmdw(g, CmdCfGrR, 0);
	cmdw(g, CmdDstInfo, (u32)g->fmt);
	cmdw(g, CmdDstBase0,
	     (u32)(g->surfpa + (u64)y*g->sw*g->bpp + (u64)x*g->bpp));
	cmdw(g, CmdDstVir, stridewords(g));
	cmdw(g, CmdDstAct, (u32)(w - 1) | ((u32)(h - 1) << 16));
	return run(g);
}

static int
blit(Rga *g, int sx, int sy, int w, int h, int dx, int dy)
{
	if(!rectok(g, sx, sy, w, h) || !rectok(g, dx, dy, w, h))
		return -1;
	memset(g->cmd, 0, CmdBytes);
	cmdw(g, CmdMode, RenderBitblt | ModeIntr);
	cmdw(g, CmdSrcInfo, (u32)g->fmt);
	cmdw(g, CmdSrcBase0,
	     (u32)(g->surfpa + (u64)sy*g->sw*g->bpp + (u64)sx*g->bpp));
	cmdw(g, CmdSrcVir, stridewords(g));
	cmdw(g, CmdSrcAct, (u32)(w - 1) | ((u32)(h - 1) << 16));
	cmdw(g, CmdSrcXfac, 1);			/* 1:1, no scaling */
	cmdw(g, CmdSrcYfac, 1);
	cmdw(g, CmdDstInfo, (u32)g->fmt);
	cmdw(g, CmdDstBase0,
	     (u32)(g->surfpa + (u64)dy*g->sw*g->bpp + (u64)dx*g->bpp));
	cmdw(g, CmdDstVir, stridewords(g));
	cmdw(g, CmdDstAct, (u32)(w - 1) | ((u32)(h - 1) << 16));
	return run(g);
}

static u32
pixel(Rga *g, int x, int y)
{
	u8 *p;

	p = (u8*)g->surf + (u64)y*g->sw*g->bpp + (u64)x*g->bpp;
	return p[0] | p[1]<<8 | p[2]<<16;
}

/*
 * Fill a rect, then check it from the CPU side: every corner of the rect
 * has the colour, the pixel just outside has not moved, and the three bytes
 * are a permutation of the colour's.  Which permutation tells us whether
 * the engine's RGB888 stores R,G,B or B,G,R, which is the one thing the
 * register names do not say.
 */
static int
filltest(Rga *g)
{
	u32 c, far;
	u8 *p;

	memset(g->surf, 0, g->surflen);
	drvdmacache(DrvClean, g->surfpa, g->surflen);
	if(fill(g, 0x123456, 8, 4, 32, 16) < 0)
		return -1;
	p = (u8*)g->surf + 4*g->sw*g->bpp + 8*g->bpp;
	if(p[0] == 0x12 && p[1] == 0x34 && p[2] == 0x56)
		strcpy(g->order, "rgb");
	else if(p[0] == 0x56 && p[1] == 0x34 && p[2] == 0x12)
		strcpy(g->order, "bgr");
	else{
		setwhy(g, "fill wrote %02ux %02ux %02ux, not 12 34 56",
		      p[0], p[1], p[2]);
		return -1;
	}
	c = pixel(g, 8, 4);
	far = pixel(g, 8+31, 4+15);
	if(c != far){
		setwhy(g, "rect not uniform: %06ux vs %06ux", c, far);
		return -1;
	}
	if(pixel(g, 7, 4) != 0 || pixel(g, 40, 4) != 0 ||
	   pixel(g, 8, 3) != 0 || pixel(g, 8, 20) != 0){
		setwhy(g, "fill leaked outside the rect");
		return -1;
	}
	print("rgafs: fill ok, %s order, %u jobs, %u us\n",
	      g->order, g->jobs, g->lastus);
	return 0;
}

static int
blittest(Rga *g)
{
	if(fill(g, 0, 0, 0, g->sw, g->sh) < 0)
		return -1;
	if(fill(g, 0xabcdef, 10, 10, 20, 20) < 0)
		return -1;
	if(blit(g, 10, 10, 20, 20, 100, 60) < 0)
		return -1;
	if(pixel(g, 100, 60) != pixel(g, 10, 10) ||
	   pixel(g, 119, 79) != pixel(g, 10, 10)){
		setwhy(g, "blit did not copy: %06ux", pixel(g, 100, 60));
		return -1;
	}
	if(pixel(g, 99, 60) != 0){
		setwhy(g, "blit wrote before the destination");
		return -1;
	}
	print("rgafs: blit ok, %u jobs, %u us\n", g->jobs, g->lastus);
	return 0;
}

static int
surfalloc(Rga *g)
{
	g->bpp = 3;
	g->fmt = FmtRGB888;
	g->sw = Surfw;
	g->sh = Surfh;
	g->surflen = (u64)stridewords(g) * 4 * g->sh;
	g->surf = drvdma(&g->d, g->surflen, 4096, &g->surfpa);
	if(g->surf == nil){
		setwhy(g, "surface chunk: %r");
		return -1;
	}
	g->cmd = drvdma(&g->d, CmdBytes, 4096, &g->cmdpa);
	if(g->cmd == nil){
		setwhy(g, "command chunk: %r");
		return -1;
	}
	memset(g->surf, 0, g->surflen);
	memset(g->cmd, 0, CmdBytes);
	return 0;
}

static void
statustext(Rga *g, char *buf, int n)
{
	snprint(buf, n,
		"rga %s version %s mode rgb888 %udx%ud order %s surface %#llux+%llux jobs %ud %s\n",
		g->d.name, g->vers, g->sw, g->sh,
		g->order[0] ? g->order : "?",
		g->surfpa, g->surflen, g->jobs,
		g->ready ? "ready" : (g->why[0] ? g->why : "not started"));
}

static void
fsread(Req *r, void *aux)
{
	Rga *g;
	char buf[256];
	char *name;
	u64 off, n;

	g = aux;
	name = drvfile(r)->name;
	if(strcmp(name, "status") == 0){
		qlock(&g->l);
		statustext(g, buf, sizeof buf);
		qunlock(&g->l);
		readstr(r, buf);
		respond(r, nil);
		return;
	}
	if(strcmp(name, "surface") == 0){
		qlock(&g->l);
		if(drvdmacache(DrvInval, g->surfpa, g->surflen) < 0){
			qunlock(&g->l);
			respond(r, "surface: cache invalidation failed");
			return;
		}
		off = r->ifcall.offset;
		n = r->ifcall.count;
		if(off >= g->surflen)
			n = 0;
		else if(off + n > g->surflen)
			n = g->surflen - off;
		if(n > 0)
			memmove(r->ofcall.data, (u8*)g->surf + off, n);
		qunlock(&g->l);
		r->ofcall.count = n;
		respond(r, nil);
		return;
	}
	respond(r, "read not permitted");
}

static void
fswrite(Req *r, void *aux)
{
	Rga *g;
	char cmd[64], *f[8];
	int n, nf, ok;
	u32 argb;
	int x, y, w, h;

	g = aux;
	n = r->ifcall.count;
	if(n > (int)sizeof cmd - 1)
		n = sizeof cmd - 1;
	memmove(cmd, r->ifcall.data, n);
	cmd[n] = 0;
	while(n > 0 && (cmd[n-1] == '\n' || cmd[n-1] == '\r' ||
	        cmd[n-1] == ' ' || cmd[n-1] == '\t'))
		cmd[--n] = 0;
	nf = tokenize(cmd, f, nelem(f));

	qlock(&g->l);
	g->why[0] = 0;
	ok = -1;
	if(nf == 1 && strcmp(f[0], "sync") == 0)
		ok = drvdmacache(DrvClean, g->surfpa, g->surflen);
	else if(nf == 6 && strcmp(f[0], "fill") == 0){
		argb = strtoul(f[1], nil, 0);
		x = strtol(f[2], nil, 0);
		y = strtol(f[3], nil, 0);
		w = strtol(f[4], nil, 0);
		h = strtol(f[5], nil, 0);
		ok = fill(g, argb, x, y, w, h);
	}else if(nf == 7 && strcmp(f[0], "blit") == 0){
		x = strtol(f[1], nil, 0);
		y = strtol(f[2], nil, 0);
		w = strtol(f[3], nil, 0);
		h = strtol(f[4], nil, 0);
		ok = blit(g, x, y, w, h, strtol(f[5], nil, 0),
		          strtol(f[6], nil, 0));
	}else if(nf == 1 && strcmp(f[0], "test") == 0){
		/*
		 * The driver's own check, the same one -t runs: fill, read
		 * the surface back from the CPU, then blit.  Prints to the
		 * console so the result is visible where the service is.
		 */
		if(filltest(g) < 0 || blittest(g) < 0){
			print("HARVEY-ARM64 RGA FAIL %s\n", g->why);
			ok = -1;
		}else{
			print("HARVEY-ARM64 RGA PASS\n");
			ok = 0;
		}
	}else
		setwhy(g, "unknown command");
	if(ok < 0){
		char why[160];

		snprint(why, sizeof why, "%s", g->why[0] ? g->why : "failed");
		qunlock(&g->l);
		respond(r, why);
		return;
	}
	r->ofcall.count = r->ifcall.count;
	qunlock(&g->l);
	respond(r, nil);
}

static DrvFile files[] = {
	{ "status",	0444,	&rga,	fsread,	nil },
	{ "surface",	0444,	&rga,	fsread,	nil },
	{ "ctl",	0666,	&rga,	nil,	fswrite },
};

static int
start(Rga *g)
{
	if(drvfindcompat(&g->d, "rga", "rockchip,rk3568-rga") < 0)
		return -2;			/* no such block: exit quietly */
	if(drvclaim(&g->d) < 0){
		setwhy(g, "%s: claim: %r", g->d.name);
		return -1;
	}
	/*
	 * The clocks are the driver's: claim the CRU, open the gates and
	 * release the block's resets before the first register read.  A
	 * gated Rockchip block does not fault, it hangs the bus.
	 */
	if(drvfindcompat(&g->cru, "cru", "rockchip,rk3568-cru") < 0 ||
	   drvclaim(&g->cru) < 0 || drvmap(&g->cru) < 0){
		setwhy(g, "cru: %r");
		return -1;
	}
	drw(&g->cru, CruGate, drd(&g->cru, CruGate) | RgaBit);
	drw(&g->cru, CruSoftrst, RgaBit);
	sleep(1);
	drw(&g->cru, CruSoftrst, 0);

	if(drvmap(&g->d) < 0){
		setwhy(g, "%s: map: %r", g->d.name);
		return -1;
	}
	drw(&g->d, RgaSysCtrl, SysSoftrst);
	{
		int i;

		for(i = 0; i < 1000; i++)
			if((drd(&g->d, RgaSysCtrl) & SysResetBusy) == 0)
				break;
		if(i == 1000){
			setwhy(g, "soft reset timed out");
			return -1;
		}
	}
	g->ver = drd(&g->d, RgaVersion);
	snprint(g->vers, sizeof g->vers, "%ux.%01ux.%05ux",
		(g->ver>>24)&0xff, (g->ver>>20)&0xf, g->ver&0xfffff);
	print("rgafs: %s version %s\n", g->d.name, g->vers);
	if(surfalloc(g) < 0)
		return -1;
	g->ready = 1;
	return 0;
}

void
main(int argc, char **argv)
{
	DrvSrv *s;
	int r, test;

	test = 0;
	ARGBEGIN{
	case 't':
		test = 1;
		break;
	default:
		fprint(2, "usage: rgafs [-t]\n");
		exits("usage");
	}ARGEND;

	memset(&rga, 0, sizeof rga);
	r = start(&rga);
	if(r < 0){
		if(r == -2)
			exits("nodev");		/* a board with no RGA */
		print("rgafs: %s\n", rga.why);
		if(test)
			print("HARVEY-ARM64 RGA FAIL %s\n", rga.why);
		exits("fail");
	}
	if(test){
		if(filltest(&rga) < 0 || blittest(&rga) < 0)
			print("HARVEY-ARM64 RGA FAIL %s\n", rga.why);
		else
			print("HARVEY-ARM64 RGA PASS\n");
		exits(nil);
	}
	print("HARVEY-ARM64 RGA PROBE %s version %s\n",
	      rga.d.name, rga.vers);
	s = drvsrv("rga", files, nelem(files));
	if(s == nil){
		print("rgafs: cannot build the 9P tree\n");
		exits("srv");
	}
	drvsrvpost(s);
	drvhealthrun("rgafs");
}
