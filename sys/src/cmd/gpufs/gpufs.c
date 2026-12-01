/*
 * gpufs - the Mali Bifrost (G52) GPU as a 9P service.
 *
 * This is the first rung: power the RK3568 PD_GPU domain, ungate the GPU
 * clocks, release the CRU resets, and read the Mali identification and
 * feature registers.  Those registers are what a job-submission driver and
 * its userspace need before anything else, and reading them proves the
 * power/clock/reset sequence on the board.
 *
 * Not here yet: the GPU MMU, job descriptors, tiler/shader power, and the
 * Bifrost job slots.  pfdev-style register definitions are from ARM's
 * mali_midg_regmap.h (the same ones panfrost uses).
 */
#include <u.h>
#include <libc.h>
#include <fcall.h>
#include <thread.h>
#include <9p.h>
#include "drv.h"
#include "shaderpack.h"
#include "shaderpack_fill.h"
#include "shaderpack_tex.h"

enum {
	PmuBase		= 0xfdd90000,
	CruBase		= 0xfdd20000,

	/* RK3568 PMU power-domain controller (PMU_PWR_DWN_CON 0xa0,
	 * PMU_BUS_IDLE_CON 0x50, status 0x98, ack 0x60, idle 0x68). */
	PmuPwr		= 0xa0,
	PmuReq		= 0x50,
	PmuStatus	= 0x98,
	PmuAck		= 0x60,
	PmuIdle		= 0x68,

	PdGpu		= 1<<0,	/* power bit */
	PdGpuReq	= 1<<1,	/* idle request/ack bit */

	/* CRU: CLK_GPU_SRC gate is CLKGATE_CON(2) bit 0, CLK_GPU is bit 3.
	 * SRST_GPU is 32 and SRST_A_GPU_NIU is 33, both in SOFTRST_CON(2). */
	CruGpuGate	= 0x300 + 2*4,
	CruGpuSoftrst	= 0x400 + 2*4,

	/* Mali top-level registers. */
	GpuId		= 0x00,
	GpuL2Features	= 0x04,
	GpuCoreFeatures	= 0x08,
	GpuTilerFeatures = 0x0c,
	GpuMemFeatures	= 0x10,
	GpuMmuFeatures	= 0x14,
	GpuAsPresent	= 0x18,
	GpuJsPresent	= 0x1c,
	GpuIntRawstat	= 0x20,
	GpuIntClear	= 0x24,
	GpuIntMask	= 0x28,
	GpuIntStat	= 0x2c,
	GpuCmd		= 0x30,
	GpuStatus	= 0x34,
	GpuFaultStatus	= 0x3c,
	GpuFaultAddrLo	= 0x40,
	GpuFaultAddrHi	= 0x44,
	GpuThreadMax	= 0xa0,
	GpuThreadMaxWg	= 0xa4,
	GpuThreadMaxBar	= 0xa8,
	GpuThreadFeatures = 0xac,
	GpuShaderPresentLo = 0x100,
	GpuShaderPresentHi = 0x104,
	GpuTilerPresentLo = 0x110,
	GpuTilerPresentHi = 0x114,
	GpuL2PresentLo	= 0x120,
	GpuL2PresentHi	= 0x124,
	GpuCoherency	= 0x300,
	GpuStackPresentLo = 0xe00,
	GpuStackPresentHi = 0xe04,

	GpuJmConfig	= 0xf00,
	GpuLatestFlush	= 0x38,
	GpuCmdSoftReset = 0x01,
	GpuIrqResetCompleted = 1<<8,
	GpuIrqMaskAll	= 0x00030f87,	/* fault, multiple, reset, power,
					 * perfcnt, clean caches */

	/* Power-on handshake. */
	L2PwronLo	= 0x1a0,
	L2ReadyLo	= 0x160,
	ShaderPwronLo	= 0x180,
	ShaderReadyLo	= 0x140,
	TilerPwronLo	= 0x190,
	TilerReadyLo	= 0x150,

	/* GPU MMU: 0x2400 + (as << 6). */
	MmuBase		= 0x2400,
	MmuAsShift	= 6,
	MmuIntRawstat	= 0x2000,
	MmuIntClear	= 0x2004,
	MmuIntMask	= 0x2008,
	AsTranstabLo	= 0x00,
	AsTranstabHi	= 0x04,
	AsMemattrLo	= 0x08,
	AsMemattrHi	= 0x0c,
	AsLockaddrLo	= 0x10,
	AsLockaddrHi	= 0x14,
	AsCommand	= 0x18,
	AsStatus	= 0x28,
	AsTranscfgLo	= 0x30,
	AsTranscfgHi	= 0x34,
	AsStatusActive	= 1<<0,

	AsCmdUpdate	= 0x01,
	AsCmdFlushPt	= 0x04,
	AsCmdFlushMem	= 0x05,

	/* Job manager: 0x1800 + (slot << 7). */
	JobIntRawstat	= 0x1000,
	JobIntClear	= 0x1004,
	JobIntMask	= 0x1008,
	JsBase		= 0x1800,
	JsStride	= 0x80,
	JobSlot		= 1,	/* JS0 fragment, JS1 vertex/tiler */
	JsHeadLo	= 0x40,
	JsHeadHi	= 0x44,
	JsAffinityLo	= 0x50,
	JsAffinityHi	= 0x54,
	JsConfig	= 0x58,
	JsCommand	= 0x60,
	JsFlushId	= 0x70,
	JsStatus	= 0x24,

	JobTypeWriteValue = 2,
	WriteValueImmediate64 = 7,

	JobVa		= 0x10000000ULL,
	DataVa		= 0x10001000ULL,
	FbVa		= 0x20000000ULL,	/* GPU view of the scanout buffer */
	LocalVa		= 0x02000000ULL,	/* scratch render target for tests */
	HeapVa		= 0x08000000ULL,	/* tiler heap for the draw diagnostic */
	SrcVa		= 0x0b000000ULL,	/* blit source surface */
	VarVa		= 0x0c000000ULL,	/* general (colour) varying buffer */
	PosVa		= 0x0d000000ULL,	/* position varying buffer */
	SurfVa		= 0x0e000000ULL,	/* off-screen submit surface */
	Heapsize	= 16*1024*1024,
	TileShift	= 4,			/* 16x16 pixel tiles */
	FbMaxPages	= 4096,
};

typedef struct Gpu Gpu;
struct Gpu {
	Drv	d;		/* the gpu@... node */
	Drv	pmu;
	Drv	cru;
	QLock	lk;

	int	powered;
	int	mapped;
	int	responded;
	char	why[160];	/* first thing that went wrong */

	u32	rawid, id, rev, major, minor, status;
	u32	l2, core, tiler, mem, mmu, as, js;
	u32	threads, threadwg, threadbar;
	u32	shaderlo, shaderhi, tilerlo, tilerhi;
	u32	l2lo, l2hi, stacklo, stackhi;
	u32	jsf[3];

	/* MMU and the first job. */
	u64	pgdpa, l1pa, l2pa, l3pa;
	u64	jobpa, datapa;
	u64	*pgd, *pt1, *pt2, *pt3;
	u32	*job;			/* job descriptors are u32 words */
	void	*locbuf;		/* scratch render target */
	u64	locpa;
	void	*drawbuf;		/* replay pool for the draw diagnostic */
	u64	drawpa;
	void	*heapbuf;		/* tiler heap for the draw diagnostic */
	u64	heappa;
	void	*srcbuf;		/* blit source surface */
	u64	srcpa;
	void	*varbuf;		/* general (colour) varying buffer */
	u64	varpa;
	void	*posbuf;		/* position varying buffer */
	u64	pospa;
	u64	blitsrcpa;		/* external blit source, 0 = test source */
	u32	blitw, blith;
	void	*presentbuf;		/* full-screen test source */
	u64	presentpa;
	void	*surfbuf;		/* off-screen render target */
	u64	surfpa;
	u64	surflen;
	void	*data;
	int	jobok;
	u64	jobval;
	char	joberr[96];
};

static Gpu gpu;
static void irqmask(Gpu*);

/* HIWORD-MASK register write: bits 31:16 are the mask, 15:0 the value. */
static void
wm(Drv *d, u32 off, u32 mask, u32 val)
{
	drw(d, off, (val & mask) | (mask << 16));
}

static void
setwhy(Gpu *g, char *fmt, ...)
{
	va_list a;

	if(g->why[0] != 0)
		return;		/* keep the first failure */
	va_start(a, fmt);
	vseprint(g->why, g->why + sizeof g->why, fmt, a);
	va_end(a);
}

/*
 * PD_GPU is power bit 0 and idle request bit 1 in the PMU controller.  The
 * sequence is the same one devxhci.c uses for PD_PIPE (and Linux's genpd
 * driver): clear power-down, wait for status to follow, clear the idle
 * request, wait for both the ack and idle bits.
 */
static int
pmuon(Gpu *g)
{
	int i;

	if(drvfindreg(&g->pmu, PmuBase) < 0 || drvmap(&g->pmu) < 0){
		setwhy(g, "no PMU at %#llux in #P", (u64)PmuBase);
		return -1;
	}
	if(drvfindreg(&g->cru, CruBase) < 0 || drvmap(&g->cru) < 0){
		setwhy(g, "no CRU at %#llux in #P", (u64)CruBase);
		return -1;
	}

	wm(&g->pmu, PmuPwr, PdGpu, 0);
	for(i = 0; i < 1000; i++){
		if((drd(&g->pmu, PmuStatus) & PdGpu) == 0)
			break;
		sleep(1);
	}
	if(i == 1000){
		setwhy(g, "PD_GPU power-on timeout (status %#ux)",
		       drd(&g->pmu, PmuStatus));
		return -1;
	}

	wm(&g->pmu, PmuReq, PdGpuReq, 0);
	for(i = 0; i < 1000; i++){
		if((drd(&g->pmu, PmuAck) & PdGpuReq) == 0 &&
		   (drd(&g->pmu, PmuIdle) & PdGpuReq) == 0)
			break;
		sleep(1);
	}
	if(i == 1000){
		setwhy(g, "PD_GPU idle timeout (ack %#ux idle %#ux)",
		       drd(&g->pmu, PmuAck), drd(&g->pmu, PmuIdle));
		return -1;
	}

	/*
	 * The GPU core rate is owned by the firmware through SCMI, so the CRU
	 * mux/div are read-only; the two gates and the resets are ours.  A
	 * cleared gate bit enables the clock (write-mask, value 0); a cleared
	 * reset bit releases it.
	 */
	wm(&g->cru, CruGpuGate, (1<<0)|(1<<3), 0);
	wm(&g->cru, CruGpuSoftrst, (1<<0)|(1<<1), 0);

	/*
	 * No interrupt handler yet: mask every source and clear whatever the
	 * boot left pending, so the GPU cannot raise a line nobody claims.
	 */
	irqmask(g);

	g->powered = 1;
	return 0;
}

static void
pmuoff(Gpu *g)
{
	if(!g->powered)
		return;
	wm(&g->pmu, PmuPwr, PdGpu, PdGpu);
	g->powered = 0;
}

/* Read the identification and feature block.  A dead bus gives 0 or ~0. */
static void
ident(Gpu *g)
{
	g->rawid = drd(&g->d, GpuId);
	/*
	 * GPU_ID2 packs arch minor in bits 27:24 and the product in 19:16.
	 * Mask like panfrost's panfrost_model_cmp: 0x74021000 is a G52
	 * (product 0x7002) with arch minor 4, not a product 0x7402.
	 */
	g->id = g->rawid >> 16;
	if(g->id & 0xf000)
		g->id &= 0xf00f;
	g->rev = g->rawid & 0xffff;
	g->major = (g->rev >> 12) & 0xf;
	g->minor = (g->rev >> 4) & 0xff;
	g->status = g->rev & 0xf;

	g->l2 = drd(&g->d, GpuL2Features);
	g->core = drd(&g->d, GpuCoreFeatures);
	g->tiler = drd(&g->d, GpuTilerFeatures);
	g->mem = drd(&g->d, GpuMemFeatures);
	g->mmu = drd(&g->d, GpuMmuFeatures);
	g->as = drd(&g->d, GpuAsPresent);
	g->js = drd(&g->d, GpuJsPresent);
	g->threads = drd(&g->d, GpuThreadMax);
	g->threadwg = drd(&g->d, GpuThreadMaxWg);
	g->threadbar = drd(&g->d, GpuThreadMaxBar);
	g->shaderlo = drd(&g->d, GpuShaderPresentLo);
	g->shaderhi = drd(&g->d, GpuShaderPresentHi);
	g->tilerlo = drd(&g->d, GpuTilerPresentLo);
	g->tilerhi = drd(&g->d, GpuTilerPresentHi);
	g->l2lo = drd(&g->d, GpuL2PresentLo);
	g->l2hi = drd(&g->d, GpuL2PresentHi);
	g->stacklo = drd(&g->d, GpuStackPresentLo);
	g->stackhi = drd(&g->d, GpuStackPresentHi);
	g->jsf[0] = drd(&g->d, 0xc0);
	g->jsf[1] = drd(&g->d, 0xc4);
	g->jsf[2] = drd(&g->d, 0xc8);

	g->responded = g->rawid != 0 && g->rawid != ~0U;
	if(!g->responded)
		setwhy(g, "GPU_ID reads %#ux (bus not responding)", g->rawid);
}

static char *
model(u32 id)
{
	switch(id){
	case 0x7000: return "g51";
	case 0x7001: return "g76";
	case 0x7002: return "g52";
	case 0x7003: return "g31";
	case 0x9001: return "g57";
	case 0x9003: return "g57";
	case 0x9093: return "g57";
	}
	return "bifrost";
}

/*
 * The quad draw: a rectangle with a per-vertex colour, so a fill can carry a
 * gradient.  Set by the ctl file and run by gpudraw mode 9.
 */
static int fbonly;		/* -f: serve fbdump without a GPU */
static int quadx, quady, quadw = 64, quadh = 64;
static u32 quadc0 = 0xff0000ff, quadc1 = 0xff0000ff;
/*
 * A blended quad writes src*Sa + dst*(1-Sa) instead of src (v7.xml:590-599
 * BLEND, 520-534 the equation, 574-582 fixed-function).  The destination is
 * the per-draw render-target clear, which the tilebuffer starts from, and
 * quadtest also paints it into the scanout so the tile is blue whether the
 * hardware starts from the clear or loads the image.
 */
static int quadblend;
static u32 quaddst;
/*
 * The source rectangle the textured quad maps onto its screen rect, in
 * normalized texture coordinates.  The ctl and quadtest take texels out of
 * the 64x64 source and divide by 64; this is what makes the quad a blit of
 * an arbitrary source rectangle, not just the whole texture.
 */
static float quadu0, quadv0, quadu1 = 1, quadv1 = 1;
/* The off-screen submit surface is the whole quad: surface == draw rect. */
static int surfw = 128, surfh = 128;

static char *
statustext(Gpu *g, char *buf, int nbuf)
{
	char *p, *e;
	u32 va, pa;

	p = buf;
	e = buf + nbuf;
	if(!g->mapped)
		return seprint(p, e, "no GPU node: %s\n", g->why);
	if(!g->powered)
		return seprint(p, e, "power off: %s\n", g->why);

	va = g->mmu & 0xff;
	pa = (g->mmu >> 8) & 0xff;
	p = seprint(p, e, "model mali-%s\n", model(g->id));
	p = seprint(p, e, "id 0x%ux raw 0x%08ux revision 0x%ux major %ud minor %ud status %ud\n",
	            g->id, g->rawid, g->rev, g->major, g->minor, g->status);
	p = seprint(p, e, "features l2 0x%08ux core 0x%08ux tiler 0x%08ux mem 0x%08ux\n",
	            g->l2, g->core, g->tiler, g->mem);
	p = seprint(p, e, "mmu 0x%08ux va %ud pa %ud as 0x%ux js 0x%ux\n",
	            g->mmu, va, pa, g->as, g->js);
	p = seprint(p, e, "js features 0x%08ux 0x%08ux 0x%08ux\n",
	            g->jsf[0], g->jsf[1], g->jsf[2]);
	p = seprint(p, e, "present shaders 0x%08ux%08ux tiler 0x%08ux%08ux l2 0x%08ux%08ux stack 0x%08ux%08ux\n",
	            g->shaderhi, g->shaderlo, g->tilerhi, g->tilerlo,
	            g->l2hi, g->l2lo, g->stackhi, g->stacklo);
	p = seprint(p, e, "threads %ud workgroup %ud barrier %ud\n",
	            g->threads, g->threadwg, g->threadbar);
	p = seprint(p, e, "power on response %s", g->responded ? "yes" : "no");
	if(g->why[0] != 0)
		p = seprint(p, e, " (%s)", g->why);
	p = seprint(p, e, "\n");
	if(g->jobok)
		p = seprint(p, e, "job pass value 0x%llux\n", g->jobval);
	else if(g->joberr[0] != 0)
		p = seprint(p, e, "job fail %s\n", g->joberr);
	return buf;
}

static char *
regstext(Gpu *g, char *buf, int nbuf)
{
	char *p, *e;
	static struct { char *name; u32 off; } reg[] = {
		{ "GPU_ID", GpuId },
		{ "L2_FEATURES", GpuL2Features },
		{ "CORE_FEATURES", GpuCoreFeatures },
		{ "TILER_FEATURES", GpuTilerFeatures },
		{ "MEM_FEATURES", GpuMemFeatures },
		{ "MMU_FEATURES", GpuMmuFeatures },
		{ "AS_PRESENT", GpuAsPresent },
		{ "JS_PRESENT", GpuJsPresent },
		{ "INT_RAWSTAT", GpuIntRawstat },
		{ "INT_MASK", GpuIntMask },
		{ "STATUS", GpuStatus },
		{ "FAULT_STATUS", GpuFaultStatus },
		{ "THREAD_MAX", GpuThreadMax },
		{ "SHADER_PRESENT_LO", GpuShaderPresentLo },
		{ "L2_PRESENT_LO", GpuL2PresentLo },
		{ "COHERENCY", GpuCoherency },
	};
	int i;

	p = buf;
	e = buf + nbuf;
	if(!g->mapped || !g->powered)
		return seprint(p, e, "unavailable\n");
	for(i = 0; i < (int)nelem(reg); i++)
		p = seprint(p, e, "%04ux %-20s 0x%08ux\n", reg[i].off,
		            reg[i].name, drd(&g->d, reg[i].off));
	return buf;
}

/* No interrupt handler yet: leave every source masked. */
static void
irqmask(Gpu *g)
{
	drw(&g->d, GpuIntMask, GpuIrqMaskAll);
	drw(&g->d, GpuIntClear, GpuIrqMaskAll);
}

/* A soft reset is the GPU's own reset, distinct from the CRU line. */
static void
softreset(Gpu *g)
{
	int i;

	drw(&g->d, GpuIntMask, GpuIrqMaskAll);
	drw(&g->d, GpuIntClear, GpuIrqMaskAll);
	drw(&g->d, GpuCmd, GpuCmdSoftReset);
	for(i = 0; i < 100; i++){
		if(drd(&g->d, GpuIntRawstat) & GpuIrqResetCompleted)
			break;
		sleep(1);
	}
	drw(&g->d, GpuIntClear, GpuIrqMaskAll);
	sleep(1);
}

/* MMU_AS(as) + off, and JS(slot) + off. */
#define ASOFF(as, off)	(MmuBase + ((as) << MmuAsShift) + (off))
#define JSOFF(slot, off) (JsBase + ((slot) * JsStride) + (off))

/* Wait for (reg & mask) == want, in milliseconds. */
static int
waitbits(Gpu *g, u32 off, u32 mask, u32 want, int ms)
{
	int i;

	for(i = 0; i < ms; i++){
		if((drd(&g->d, off) & mask) == want)
			return 0;
		sleep(1);
	}
	return -1;
}

/*
 * Power the L2, shader and tiler.  The present bitmaps were read with the
 * feature block; a write-value job needs at least L2, and the others are
 * powered now so the first shader job does not have to repeat this.
 */
static int
gpupower(Gpu *g)
{
	u32 l2, sh, ti;

	l2 = g->l2lo & 1;
	sh = g->shaderlo & 1;
	ti = g->tilerlo & 1;
	if(l2 == 0 || sh == 0 || ti == 0){
		setwhy(g, "no L2/shader/tiler present (%ux/%ux/%ux)",
		       g->l2lo, g->shaderlo, g->tilerlo);
		return -1;
	}

	/* G52 has HW_FEATURE_IDVS_GROUP_SIZE; Linux writes the default. */
	drw(&g->d, GpuJmConfig, 0xf << 16);

	drw(&g->d, L2PwronLo, l2);
	if(waitbits(g, L2ReadyLo, l2, l2, 100) < 0){
		setwhy(g, "L2 power-on timeout (ready %#ux)", drd(&g->d, L2ReadyLo));
		return -1;
	}
	drw(&g->d, ShaderPwronLo, sh);
	if(waitbits(g, ShaderReadyLo, sh, sh, 100) < 0){
		setwhy(g, "shader power-on timeout (ready %#ux)",
		       drd(&g->d, ShaderReadyLo));
		return -1;
	}
	drw(&g->d, TilerPwronLo, ti);
	if(waitbits(g, TilerReadyLo, ti, ti, 100) < 0){
		setwhy(g, "tiler power-on timeout (ready %#ux)",
		       drd(&g->d, TilerReadyLo));
		return -1;
	}
	return 0;
}

/* One 4 KiB, zeroed page from the #P DMA arena, with its physical address. */
static void *
dmazero(Gpu *g, u64 *pa)
{
	void *p;

	p = drvdma(&g->d, 4096, 4096, pa);
	if(p != nil)
		memset(p, 0, 4096);
	return p;
}

/*
 * Mali LPAE is always a four-level table, even for the G52's 35-bit VA:
 * the top level has one entry (pgd_bits = 0), then 512 entries per level.
 * A 4 KiB leaf lives at level 3; level shifts are 39, 30, 21, 12.
 */
static int
mmuidx(u64 va, int lvl)
{
	if(lvl == 0)
		return 0;
	return (va >> ((4 - lvl) * 9 + 3)) & 0x1ff;
}

static u64
tablepte(u64 pa)
{
	return (pa & ~0xfffULL) | 3;	/* TYPE_TABLE */
}

/*
 * A normal cached read/write page: TYPE_BLOCK, HAP read+write (Mali uses
 * the stage-2-like permission bits), attribute index 1 (the 0x8d write
 * allocate memattr), outer shareable.  Mali does not use the AF bit.
 */
static u64
pagepte(u64 pa)
{
	/*
	 * ARM_MALI_LPAE leaf as io-pgtable-arm builds it for
	 * IOMMU_READ|IOMMU_WRITE|IOMMU_CACHE: stage-2-like permissions
	 * (HAP bits 6:7), stage-1-like attributes.
	 *
	 *   TYPE_BLOCK (1) | ATTRIDX_CACHE (1 << 2) | HAP_READ (1 << 6)
	 *   | HAP_WRITE (1 << 7) | SH_OS (2 << 8)   ==  0x2c5
	 *
	 * HAP_READ|HAP_WRITE is what lets the GPU fetch the job header and
	 * write the exception status back into it.  Note that the stage-1
	 * nG/AP bits are meaningless here: setting AP_RDONLY (bit 7)
	 * actually clears HAP_WRITE, and the job then faults on its own
	 * header address.
	 */
	return (pa & ~0xfffULL) | 0x2c5ULL;
}

static void
mmumap(Gpu *g, u64 va, u64 pa)
{
	g->pgd[0] = tablepte(g->l1pa);
	g->pt1[mmuidx(va, 1)] = tablepte(g->l2pa);
	g->pt2[mmuidx(va, 2)] = tablepte(g->l3pa);
	g->pt3[mmuidx(va, 3)] = pagepte(pa);
}

/* Wait for the address space to be idle, issue a command, wait again. */
static int
mmucmd(Gpu *g, u32 cmd)
{
	if(waitbits(g, ASOFF(0, AsStatus), AsStatusActive, 0, 100) < 0)
		return -1;
	drw(&g->d, ASOFF(0, AsCommand), cmd);
	return waitbits(g, ASOFF(0, AsStatus), AsStatusActive, 0, 100);
}

static void
mmuclean(Gpu *g)
{
	drvdmacache(DrvClean, g->pgdpa, 4096);
	drvdmacache(DrvClean, g->l1pa, 4096);
	drvdmacache(DrvClean, g->l2pa, 4096);
	drvdmacache(DrvClean, g->l3pa, 4096);
	drvdmacache(DrvClean, g->jobpa, 4096);
	drvdmacache(DrvClean, g->datapa, 4096);
}

static int
mmuinit(Gpu *g)
{
	if(g->pgd != nil)
		return 0;

	g->pgd = dmazero(g, &g->pgdpa);
	g->pt1 = dmazero(g, &g->l1pa);
	g->pt2 = dmazero(g, &g->l2pa);
	g->pt3 = dmazero(g, &g->l3pa);
	g->job = dmazero(g, &g->jobpa);
	g->data = dmazero(g, &g->datapa);
	if(g->pgd == nil || g->pt1 == nil || g->pt2 == nil || g->pt3 == nil ||
	   g->job == nil || g->data == nil){
		setwhy(g, "cannot allocate GPU page tables or buffers");
		return -1;
	}

	mmumap(g, JobVa, g->jobpa);
	mmumap(g, DataVa, g->datapa);
	mmuclean(g);
	return 0;
}

static int
mmuprogram(Gpu *g)
{
	u64 transtab, memattr;

	/* PGD | READ_INNER | ADRMODE_TABLE.  The GPU is not coherent, so
	 * SHARE_OUTER (bit 4) is not set. */
	transtab = g->pgdpa | 0x7;
	memattr = 0x008d0088ULL;	/* NC 0x88, WB 0x8d, DEV 0x88 */

	if(mmucmd(g, AsCmdFlushMem) < 0){
		setwhy(g, "MMU flush before enable failed");
		return -1;
	}
	drw(&g->d, ASOFF(0, AsTranstabLo), (u32)transtab);
	drw(&g->d, ASOFF(0, AsTranstabHi), (u32)(transtab >> 32));
	drw(&g->d, ASOFF(0, AsMemattrLo), (u32)memattr);
	drw(&g->d, ASOFF(0, AsMemattrHi), (u32)(memattr >> 32));
	drw(&g->d, ASOFF(0, AsTranscfgLo), 0);	/* ADRMODE_LEGACY */
	drw(&g->d, ASOFF(0, AsTranscfgHi), 0);
	if(mmucmd(g, AsCmdUpdate) < 0){
		setwhy(g, "MMU update failed");
		return -1;
	}
	drw(&g->d, MmuIntClear, 0xffffffff);
	drw(&g->d, MmuIntMask, 0);		/* poll, no IRQ */
	return 0;
}

static void
gpudump(Gpu *g)
{
	int i;

	if(g->pgd == nil)
		return;
	print("gpufs: AS transtab %#ux/%#ux memattr %#ux/%#ux transcfg %#ux/%#ux status %#ux\n",
	      drd(&g->d, ASOFF(0, AsTranstabLo)), drd(&g->d, ASOFF(0, AsTranstabHi)),
	      drd(&g->d, ASOFF(0, AsMemattrLo)), drd(&g->d, ASOFF(0, AsMemattrHi)),
	      drd(&g->d, ASOFF(0, AsTranscfgLo)), drd(&g->d, ASOFF(0, AsTranscfgHi)),
	      drd(&g->d, ASOFF(0, AsStatus)));
	print("gpufs: PTE pgd %#llux l1 %#llux l2 %#llux l3[0] %#llux l3[1] %#llux\n",
	      g->pgd[0], g->pt1[mmuidx(JobVa, 1)],
	      g->pt2[mmuidx(JobVa, 2)], g->pt3[0], g->pt3[1]);
	print("gpufs: job");
	for(i = 0; i < 14; i++)
		print(" %#ux", (u32)g->job[i]);
	print("\n");
	print("gpufs: JS cfg %#ux headnext %#ux/%#ux head %#ux tail %#ux status %#ux state %#ux fault %#ux addr %#llux\n",
	      drd(&g->d, JSOFF(JobSlot, JsConfig)),
	      drd(&g->d, JSOFF(JobSlot, JsHeadLo)), drd(&g->d, JSOFF(JobSlot, JsHeadHi)),
	      drd(&g->d, JSOFF(JobSlot, 0x00)), drd(&g->d, JSOFF(JobSlot, 0x08)),
	      drd(&g->d, JSOFF(JobSlot, JsStatus)), drd(&g->d, 0x1010),
	      drd(&g->d, GpuFaultStatus),
	      ((u64)drd(&g->d, GpuFaultAddrHi) << 32) | drd(&g->d, GpuFaultAddrLo));
}

/* Drop stale GPU L2 lines so the job manager sees the CPU-written header. */
static void
gpucacheflush(Gpu *g)
{
	int i;

	drw(&g->d, GpuCmd, 0x08);	/* CLEAN_INV_CACHES */
	for(i = 0; i < 100; i++){
		if(drd(&g->d, GpuIntRawstat) & (1 << 17))
			break;
		sleep(1);
	}
	drw(&g->d, GpuIntClear, 1 << 17);
}

/* Submit one job at a GPU VA. */
static int
runjob(Gpu *g, int slot, u64 head, u32 cfg, u32 index, u32 type, u64 addr, u64 val, u32 *rawp)
{
	u32 raw;
	int i, done, err;

	done = err = 0;
	memset(g->job, 0, 4096);
	g->job[4] = 1 | (type << 1) | (index << 16);
	if(type == JobTypeWriteValue){
		g->job[8] = addr;
		g->job[9] = (u64)addr >> 32;
		g->job[10] = WriteValueImmediate64;
		g->job[12] = (u32)val;
		g->job[13] = (u32)(val >> 32);
	}
	drvdmacache(DrvClean, g->jobpa, 4096);
	gpucacheflush(g);

	drw(&g->d, JobIntClear, 0x70007);
	drw(&g->d, JobIntMask, 0x70007);
	drw(&g->d, JSOFF(slot, JsFlushId), drd(&g->d, GpuLatestFlush));
	drw(&g->d, JSOFF(slot, JsHeadLo), (u32)head);
	drw(&g->d, JSOFF(slot, JsHeadHi), (u32)(head >> 32));
	drw(&g->d, JSOFF(slot, JsAffinityLo), 1);
	drw(&g->d, JSOFF(slot, JsAffinityHi), 0);
	cfg |= (1 << 14);	/* FLUSH_REDUCTION, G52 */
	drw(&g->d, JSOFF(slot, JsConfig), cfg);
	drw(&g->d, JSOFF(slot, JsCommand), 1);

	for(i = 0; i < 1000; i++){
		raw = drd(&g->d, JobIntRawstat);
		if(raw & (1 << slot)){
			done = 1;
			break;
		}
		if(raw & (1 << (slot + 16))){
			err = 1;
			break;
		}
		sleep(1);
	}
	drw(&g->d, JobIntClear, (1 << slot) | (1 << (slot + 16)));
	if(rawp != nil)
		*rawp = raw;
	return done ? 0 : (err ? -1 : -2);
}

static void
identitytest(Gpu *g)
{
	u32 raw;
	int r;

	if(mmuinit(g) < 0)
		return;
	if(mmucmd(g, AsCmdFlushMem) < 0)
		return;
	drw(&g->d, ASOFF(0, AsTranstabLo), 2);	/* LPAE identity */
	drw(&g->d, ASOFF(0, AsTranstabHi), 0);
	drw(&g->d, ASOFF(0, AsMemattrLo), 0x008d0088);
	drw(&g->d, ASOFF(0, AsMemattrHi), 0);
	drw(&g->d, ASOFF(0, AsTranscfgLo), 0);
	drw(&g->d, ASOFF(0, AsTranscfgHi), 0);
	if(mmucmd(g, AsCmdUpdate) < 0)
		return;
	drw(&g->d, MmuIntClear, 0xffffffff);
	drw(&g->d, MmuIntMask, 0);

	r = runjob(g, 1, g->jobpa, 0x83300, 1, 1, 0, 0, &raw);
	print("gpufs: ident null %d raw %#ux js %#ux\n", r, raw,
	      drd(&g->d, JSOFF(1, JsStatus)));
	*(u64 *)g->data = 0;
	drvdmacache(DrvClean, g->datapa, 4096);
	r = runjob(g, 1, g->jobpa, 0x83300, 1, JobTypeWriteValue,
	           g->datapa, 0xcafebabedeadbeefULL, &raw);
	drvdmacache(DrvInval, g->datapa, 4096);
	print("gpufs: ident write %d raw %#ux js %#ux value %#llux\n", r, raw,
	      drd(&g->d, JSOFF(1, JsStatus)), *(u64 *)g->data);
}

/*
 * AArch64 4K page tables, as the Bifrost vendor driver uses for the job
 * manager: three levels from start_level 1, 32 entries in the PGD, leaf
 * PTEs with AF/SH_IS/ATTRINDX and TYPE_PAGE (0xf07 for cached RW).
 */
static u64
a64pte(u64 pa)
{
	return (pa & ~0xfffULL) | 0xe43ULL;	/* NC, SH_OS, AP_UNPRIV */
}

static int
mmuprogram_a64(Gpu *g)
{
	u64 transcfg;

	memset(g->pgd, 0, 4096);
	memset(g->pt2, 0, 4096);
	memset(g->pt3, 0, 4096);
	g->pgd[(JobVa >> 30) & 0x1f] = tablepte(g->l2pa);
	g->pt2[(JobVa >> 21) & 0x1ff] = tablepte(g->l3pa);
	g->pt3[(JobVa >> 12) & 0x1ff] = a64pte(g->jobpa);
	g->pt3[(DataVa >> 12) & 0x1ff] = a64pte(g->datapa);
	drvdmacache(DrvClean, g->pgdpa, 4096);
	drvdmacache(DrvClean, g->l2pa, 4096);
	drvdmacache(DrvClean, g->l3pa, 4096);

	transcfg = (2ULL << 24) | (1ULL << 30) | 6 | (20ULL << 6);
	if(mmucmd(g, AsCmdFlushMem) < 0)
		return -1;
	drw(&g->d, ASOFF(0, AsTranstabLo), (u32)g->pgdpa);
	drw(&g->d, ASOFF(0, AsTranstabHi), (u32)(g->pgdpa >> 32));
	drw(&g->d, ASOFF(0, AsMemattrLo), 0x8f4c);	/* 0 NC, 1 WB */
	drw(&g->d, ASOFF(0, AsMemattrHi), 0);
	drw(&g->d, ASOFF(0, AsTranscfgLo), (u32)transcfg);
	drw(&g->d, ASOFF(0, AsTranscfgHi), (u32)(transcfg >> 32));
	if(mmucmd(g, AsCmdUpdate) < 0)
		return -1;
	drw(&g->d, MmuIntClear, 0xffffffff);
	drw(&g->d, MmuIntMask, 0);
	return 0;
}

static void
identitymatrix(Gpu *g)
{
	static u32 cfgs[] = { 0x87300, 0x87b00, 0x83300, 0x83700 };
	u32 raw;
	int idx, c, r;

	if(mmuinit(g) < 0)
		return;
	if(mmuprogram_a64(g) < 0)
		return;

	for(idx = 0; idx < 2; idx++){
		for(c = 0; c < (int)nelem(cfgs); c++){
			r = runjob(g, 1, JobVa, cfgs[c], idx, 1, 0, 0, &raw);
			print("gpufs: matrix idx %d cfg %#ux null r %d raw %#ux js %#ux as %#ux addr %#llux\n",
			      idx, cfgs[c], r, raw,
			      drd(&g->d, JSOFF(1, JsStatus)),
			      drd(&g->d, ASOFF(0, 0x1c)),
			      ((u64)drd(&g->d, ASOFF(0, 0x24)) << 32) |
			      drd(&g->d, ASOFF(0, 0x20)));
			if(r == 0){
				*(u64 *)g->data = 0;
				drvdmacache(DrvClean, g->datapa, 4096);
				r = runjob(g, 1, JobVa, cfgs[c], idx,
				           JobTypeWriteValue, DataVa,
				           0xcafebabedeadbeefULL, &raw);
				drvdmacache(DrvInval, g->datapa, 4096);
				print("gpufs: matrix idx %d cfg %#ux write r %d raw %#ux js %#ux value %#llux\n",
				      idx, cfgs[c], r, raw,
				      drd(&g->d, JSOFF(1, JsStatus)),
				      *(u64 *)g->data);
			}
		}
	}

	*(u64 *)g->data = 0;
	drvdmacache(DrvClean, g->datapa, 4096);
	r = runjob(g, 1, JobVa, 0x83700, 1, JobTypeWriteValue, DataVa,
	           0xcafebabedeadbeefULL, &raw);
	drvdmacache(DrvInval, g->datapa, 4096);
	print("gpufs: a64 write r %d raw %#ux js %#ux value %#llux\n",
	      r, raw, drd(&g->d, JSOFF(1, JsStatus)), *(u64 *)g->data);
	r = runjob(g, 1, JobVa, 0x83700, 1, 3, 0, 0, &raw);
	print("gpufs: a64 flush r %d raw %#ux js %#ux\n", r, raw,
	      drd(&g->d, JSOFF(1, JsStatus)));
}

/* Dump the whole GPU control block so it can be compared with Linux. */
static void
dumpregs(Gpu *g)
{
	int i;

	for(i = 0; i < 0x100; i += 8)
		print("gpufs: r%03ux %#ux %#ux %#ux %#ux %#ux %#ux %#ux %#ux\n", i,
		      drd(&g->d, i + 0), drd(&g->d, i + 4), drd(&g->d, i + 8),
		      drd(&g->d, i + 12), drd(&g->d, i + 16), drd(&g->d, i + 20),
		      drd(&g->d, i + 24), drd(&g->d, i + 28));
}

/*
 * Set the GPU power-manager override bits that the Amlogic quirk applies to
 * every Mali-G52, then run the NULL job again.
 */
static void
pwrtest(Gpu *g)
{
	u32 raw;
	int k;

	print("gpufs: pwr before key %#ux ovr0 %#ux ovr1 %#ux\n",
	      drd(&g->d, 0x50), drd(&g->d, 0x54), drd(&g->d, 0x58));
	if(mmuinit(g) < 0)
		return;
	softreset(g);
	drw(&g->d, 0x50, 0x2968A819);
	drw(&g->d, 0x58, 0xfff | (0x20 << 16));
	print("gpufs: pwr after key %#ux ovr0 %#ux ovr1 %#ux\n",
	      drd(&g->d, 0x50), drd(&g->d, 0x54), drd(&g->d, 0x58));
	if(gpupower(g) < 0 || mmuprogram(g) < 0)
		return;

	memset(g->job, 0, 4096);
	g->job[4] = 1 | (1 << 1) | (1 << 16);
	drvdmacache(DrvClean, g->jobpa, 4096);
	gpucacheflush(g);

	drw(&g->d, JobIntClear, 0x70007);
	drw(&g->d, JobIntMask, 0x70007);
	drw(&g->d, JSOFF(1, JsHeadLo), (u32)JobVa);
	drw(&g->d, JSOFF(1, JsHeadHi), (u32)((u64)JobVa >> 32));
	drw(&g->d, JSOFF(1, JsAffinityLo), 1);
	drw(&g->d, JSOFF(1, JsAffinityHi), 0);
	drw(&g->d, JSOFF(1, JsConfig), 0x87300);
	drw(&g->d, JSOFF(1, JsFlushId), drd(&g->d, GpuLatestFlush));
	drw(&g->d, JSOFF(1, JsCommand), 1);

	raw = 0;
	for(k = 0; k < 100; k++){
		raw = drd(&g->d, JobIntRawstat);
		if(raw & ((1 << 1) | (1 << 17)))
			break;
		sleep(1);
	}
	print("gpufs: pwr raw %#ux js %#ux asfault %#ux\n", raw,
	      drd(&g->d, JSOFF(1, JsStatus)), drd(&g->d, ASOFF(0, 0x1c)));
	drw(&g->d, JobIntClear, 0x70007);
}

/*
 * A GPU clear into the VOP scanout buffer.
 *
 * Shape taken from a chain captured from Linux panfrost on this board: one
 * FRAGMENT job on JS0 with Next=0, and a framebuffer descriptor whose colour
 * render target carries the clear value.  No tiler job and no shader.
 */
typedef struct Fbinfo Fbinfo;
struct Fbinfo {
	u64 pa;
	u64 size;
	u32 width;
	u32 height;
	u32 stride;
};

static int
fbinfo(Fbinfo *fi)
{
	char buf[128];
	int fd, n;
	char *p;

	fi->pa = 0;
	fi->size = 0;
	fi->width = fi->height = fi->stride = 0;

	fd = open("/dev/display/phys", OREAD);
	if(fd < 0)
		return -1;
	n = read(fd, buf, sizeof buf - 1);
	close(fd);
	if(n <= 0)
		return -1;
	buf[n] = 0;
	fi->pa = strtoull(buf, &p, 0);
	fi->size = strtoull(p, nil, 0);

	fd = open("/dev/display/ctl", OREAD);
	if(fd < 0)
		return -1;
	n = read(fd, buf, sizeof buf - 1);
	close(fd);
	if(n <= 0)
		return -1;
	buf[n] = 0;
	if(strncmp(buf, "vop 1 xrgb8888 ", 15) != 0)
		return -1;
	p = buf + 15;
	fi->width = strtoul(p, &p, 10);
	fi->height = strtoul(p, &p, 10);
	fi->stride = strtoul(p, &p, 10);
	return (fi->pa != 0 && fi->size != 0 && fi->width != 0) ? 0 : -1;
}

/* JS_STATUS names, from the kernel's exception table (confirmed in the
 * shipped panfrost.ko) and the vendor JS_STATUS macros. */
static char *
jsname(u32 st)
{
	switch(st & 0xff){
	case 0x00: return "ok";
	case 0x02: return "interrupted";
	case 0x03: return "stopped";
	case 0x04: return "terminated";
	case 0x40: return "CONFIG_FAULT";
	case 0x41: return "POWER_FAULT";
	case 0x42: return "READ_FAULT";
	case 0x43: return "WRITE_FAULT";
	case 0x44: return "AFFINITY_FAULT";
	case 0x48: return "BUS_FAULT";
	case 0x50: return "INSTR_INVALID_PC";
	case 0x51: return "INSTR_INVALID_ENC";
	case 0x52: return "INSTR_TYPE_MISMATCH";
	case 0x53: return "INSTR_OPERAND_FAULT";
	case 0x54: return "INSTR_TLS_FAULT";
	case 0x55: return "INSTR_BARRIER_FAULT";
	case 0x56: return "INSTR_ALIGN_FAULT";
	case 0x58: return "DATA_INVALID_FAULT";
	case 0x59: return "TILE_RANGE_FAULT";
	case 0x5a: return "ADDR_RANGE_FAULT";
	case 0x60: return "OUT_OF_MEMORY";
	case 0x7f: return "UNKNOWN";
	default: return "?";
	}
}

static int mapgpu(Gpu *g, u64 va, u64 pa, u64 size);

/* Put the GPU back into a known state after a job faults or hangs. */
static void
gpurecover(Gpu *g)
{
	print("gpufs: resetting after job failure\n");
	softreset(g);
	if(gpupower(g) < 0 || mmuprogram(g) < 0)
		print("gpufs: reset failed\n");
}

/* Submit a job header that is already in GPU memory. */
static int
submitat(Gpu *g, int slot, u64 head, u32 cfg, u32 *rawp, u32 *statp)
{
	u32 raw;
	int i, done, err;

	done = err = 0;
	raw = 0;
	gpucacheflush(g);
	drw(&g->d, JobIntClear, 0x70007);
	drw(&g->d, JobIntMask, 0x70007);
	drw(&g->d, JSOFF(slot, JsFlushId), drd(&g->d, GpuLatestFlush));
	drw(&g->d, JSOFF(slot, JsHeadLo), (u32)head);
	drw(&g->d, JSOFF(slot, JsHeadHi), (u32)(head >> 32));
	drw(&g->d, JSOFF(slot, JsAffinityLo), 1);
	drw(&g->d, JSOFF(slot, JsAffinityHi), 0);
	drw(&g->d, JSOFF(slot, JsConfig), cfg);
	drw(&g->d, JSOFF(slot, JsCommand), 1);
	for(i = 0; i < 2000; i++){
		raw = drd(&g->d, JobIntRawstat);
		if(raw & (1 << slot)){ done = 1; break; }
		if(raw & (1 << (slot + 16))){ err = 1; break; }
		sleep(1);
	}
	if(rawp != nil)
		*rawp = raw;
	if(statp != nil)
		*statp = drd(&g->d, JSOFF(slot, JsStatus));
	drw(&g->d, JobIntClear, (1 << slot) | (1 << (slot + 16)));
	if(!done){
		/*
		 * What the stuck slot was doing, before the reset throws the
		 * state away: the head it took, the tail it has not
		 * reached, the next head, the slot and address-space faults.
		 * A head between two 64-byte headers is a job in progress;
		 * head == tail with a pending command is a job that never
		 * started.
		 */
		print("gpufs: stuck slot %d irq=%#ux head=%#llux tail=%#llux next=%#llux st=%#ux\n",
		      slot, raw,
		      (u64)drd(&g->d, JSOFF(slot, 0x00)) |
		      ((u64)drd(&g->d, JSOFF(slot, 0x04)) << 32),
		      (u64)drd(&g->d, JSOFF(slot, 0x08)) |
		      ((u64)drd(&g->d, JSOFF(slot, 0x0c)) << 32),
		      (u64)drd(&g->d, JSOFF(slot, JsHeadLo)) |
		      ((u64)drd(&g->d, JSOFF(slot, JsHeadHi)) << 32),
		      drd(&g->d, JSOFF(slot, JsStatus)));
		print("gpufs: stuck as0 fault=%#ux addr=%#llux mmu=%#ux gpu=%#ux %#llux\n",
		      drd(&g->d, ASOFF(0, 0x1c)),
		      ((u64)drd(&g->d, ASOFF(0, 0x24)) << 32) |
		      drd(&g->d, ASOFF(0, 0x20)),
		      drd(&g->d, MmuIntRawstat),
		      drd(&g->d, GpuFaultStatus),
		      ((u64)drd(&g->d, GpuFaultAddrHi) << 32) |
		      drd(&g->d, GpuFaultAddrLo));
		gpurecover(g);
	}
	return done ? 0 : (err ? -1 : -2);
}

/*
 * Render a frame with descriptors we build ourselves.
 *
 * Everything the hardware walks is placed at a fixed virtual address, so the
 * pointers the descriptors carry can be baked at compile time: the sample
 * position table at 0xa000000, the vertex data at 0xa008000, the framebuffer
 * descriptor and its render target at 0xa009000, the attribute, varying, TLS,
 * viewport and draw descriptors around them, and the indexed vertex job and
 * fragment job at 0xa009300 and 0xa009580.  gpucc packs all of them from the
 * same tables Mesa uses.  The tiler heap gets its own 4 MiB at 0x08000000.
 *
 * The heap is GPU-initialised: panfrost creates it PAN_BO_INVISIBLE and
 * writes nothing into it, so a zeroed buffer with bottom == base and a zero
 * polygon list is what the driver hands over.
 */

/* Six vertices: two triangles of (position, attribute), 32 bytes each.
 * Screen coordinates go to clip space here; the shader's baked viewport
 * transform maps them back.  The second attribute is the vertex colour for
 * mode 9 and (u, v, 0, 1) for the textured quad in mode 10. */
static void
quadverts(void *p, int tex)
{
	float *v, nx0, nx1, ny0, ny1, r0, g0, b0, a0, r1, g1, b1, a1;
	float sx[6], sy[6];
	int i;

	v = p;
	nx0 = 2.0f*quadx/1920.0f - 1.0f;
	ny0 = 2.0f*quady/1080.0f - 1.0f;
	nx1 = 2.0f*(quadx + quadw)/1920.0f - 1.0f;
	ny1 = 2.0f*(quady + quadh)/1080.0f - 1.0f;
	r0 = (quadc0 & 0xff) / 255.0f;
	g0 = (quadc0 >> 8 & 0xff) / 255.0f;
	b0 = (quadc0 >> 16 & 0xff) / 255.0f;
	a0 = (quadc0 >> 24 & 0xff) / 255.0f;
	r1 = (quadc1 & 0xff) / 255.0f;
	g1 = (quadc1 >> 8 & 0xff) / 255.0f;
	b1 = (quadc1 >> 16 & 0xff) / 255.0f;
	a1 = (quadc1 >> 24 & 0xff) / 255.0f;
	{
		/* Six vertices, four floats each.  This was [12]: the
		 * initializer was truncated and i=3..5 read past it, so
		 * the second triangle's attributes were stack garbage
		 * (observed as the transform of (0,0,0,0)). */
		float xyz[24] = {
			nx0, ny0, 0, 1, nx1, ny0, 0, 1, nx0, ny1, 0, 1,
			nx1, ny0, 0, 1, nx1, ny1, 0, 1, nx0, ny1, 0, 1,
		};
		sx[0] = sx[2] = sx[5] = quadx;
		sx[1] = sx[3] = sx[4] = quadx + quadw;
		sy[0] = sy[1] = sy[3] = quady;
		sy[2] = sy[4] = sy[5] = quady + quadh;
		for(i = 0; i < 6; i++){
			float *q = v + i*8;

			q[0] = xyz[i*4+0];
			q[1] = xyz[i*4+1];
			q[2] = xyz[i*4+2];
			q[3] = xyz[i*4+3];
			if(tex){
				/* The texture's source rectangle over the quad,
				 * with v increasing down the screen: the
				 * blit's proven orientation (its uv is
				 * FragCoord over the frame). */
				q[4] = quadu0 + (sx[i] - quadx) / quadw *
				       (quadu1 - quadu0);
				q[5] = quadv0 + (sy[i] - quady) / quadh *
				       (quadv1 - quadv0);
				q[6] = 0;
				q[7] = 1;
			}else if(i == 0 || i == 1 || i == 3){
				/* the gradient runs down the quad */
				q[4] = r0; q[5] = g0; q[6] = b0; q[7] = a0;
			}else{
				q[4] = r1; q[5] = g1; q[6] = b1; q[7] = a1;
			}
		}
	}
}

/*
 * Print the descriptor words the fragment job reads, at the offsets Mesa's
 * genxml gives them: framebuffer parameters 0-12, the render target at
 * +0x80, the fragment job payload at +0x5a0, and the indexed vertex job at
 * +0x300.  A host-side test decodes these, so a wrong offset, a full-frame
 * bound or a vertex job that shades fewer vertices than it indexes shows in
 * a serial log.
 */
static void
fbddump(Gpu *g, u32 *d, u32 *vs)
{
	u32 *rt = d + 0x80/4;
	u32 *jp = d + 0x580/4 + 8;
	u32 *ivj = d + 0x300/4;

	print("gpufs: fbd params 0=%#ux 4=%#ux 8=%#ux 9=%#ux 10=%#ux 11=%#ux 12=%#ux\n",
	      d[0], d[4], d[8], d[9], d[10], d[11], d[12]);
	print("gpufs: fbd rt 0=%#ux 1=%#ux 8=%#ux 9=%#ux 10=%#ux 12=%#ux 13=%#ux 14=%#ux 15=%#ux\n",
	      rt[0], rt[1], rt[8], rt[9], rt[10], rt[12], rt[13], rt[14],
	      rt[15]);
	print("gpufs: fbd fragjob 0=%#ux 1=%#ux 2=%#ux 3=%#ux\n",
	      jp[0], jp[1], jp[2], jp[3]);
	print("gpufs: fbd ivj 4=%#ux 8=%#ux 9=%#ux 10=%#ux 13=%#ux 18=%#ux\n",
	      ivj[4], ivj[8], ivj[9], ivj[10], ivj[0x0D], ivj[0x12]);
	print("gpufs: fbd vsrsd 0=%#ux 3=%#ux 12=%#ux 13=%#ux 14=%#ux 15=%#ux\n",
	      vs[0], vs[3], vs[0x0C], vs[0x0D], vs[0x0E], vs[0x0F]);
	print("gpufs: fbd fragdraw 0=%#ux 4=%#ux 20=%#ux 22=%#ux\n",
	      d[0x380/4 + 0], d[0x380/4 + 4], d[0x380/4 + 20],
	      d[0x380/4 + 22]);
	print("gpufs: fbd shaders vs %#x+%ud sec %#ux frag %#ux+%ud\n",
	      0xA003000, (u32)sizeof shader_fillvert_bin, vs[0x0E],
	      d[0x240/4], (u32)sizeof shader_fillfrag_bin);
	/*
	 * The tiler's vertex draw and the first vertex: position at +0x8000
	 * (attribute 0, stride 32), the draw pointers at +0x9400, and the
	 * attribute descriptors at +0x9140/+0x9160.
	 */
	{
		u32 *av = d - 0x400;		/* pool + 0x8000, 0x1000 B back */
		u32 *vd = d + 0x100;		/* pool + 0x9400, 0x400 B on */
		int i;
		u32 *ab = d + 0x50;		/* pool + 0x9140 */
		u32 *at = d + 0x58;		/* pool + 0x9160 */

		print("gpufs: fbd vertdraw 4=%#ux 16=%#ux 18=%#ux 20=%#ux 22=%#ux\n",
		      vd[4], vd[16], vd[18], vd[20], vd[22]);
		print("gpufs: fbd attrib");
		for(i = 0; i < 48; i++)
			print(" %#ux", av[i]);
		print("\n");
		print("gpufs: fbd attrdesc abuf %#ux %#ux %#ux attr %#ux %#ux %#ux %#ux\n",
		      ab[0], ab[2], ab[3], at[0], at[1], at[2], at[3]);
		print("gpufs: fbd mem pool=%#llux heap=%#llux var=%#llux pos=%#llux\n",
		      g->drawpa, g->heappa, g->varpa, g->pospa);
		{
			/*
			 * Use the same base as the other dumps (d is
			 * pool+0x9000), and print both bases: if g->drawbuf
			 * and d-0x9000 differ, this dump was reading the
			 * wrong pool and "zero" says nothing about the GPU.
			 */
			u8 *pb = (u8 *)d - 0x9000;

			print("gpufs: fbd varbase drawbuf=%#llux dbase=%#llux\n",
			      (u64)(uintptr)g->drawbuf, (u64)(uintptr)pb);
			print("gpufs: fbd vartab gen=%#ux pos=%#ux v0=%#ux v1=%#ux v2=%#ux f0=%#ux\n",
			      *(u32 *)(pb + 0x92a0), *(u32 *)(pb + 0x92b0),
			      *(u32 *)(pb + 0x2040), *(u32 *)(pb + 0x2048),
			      *(u32 *)(pb + 0x2050), *(u32 *)(pb + 0x2080));
			print("gpufs: fbd fragrsd 0=%#ux 2=%#ux 3=%#ux 4=%#ux blend %#ux %#ux %#ux %#ux 15=%#ux\n",
			      d[0x240/4 + 0], d[0x240/4 + 2], d[0x240/4 + 3],
			      d[0x240/4 + 4],
			      d[0x280/4 + 0], d[0x280/4 + 1], d[0x280/4 + 2],
			      d[0x280/4 + 3], d[0x240/4 + 15]);
		}
		print("gpufs: fbd tilerctx 0=%#ux 1=%#ux 2=%#ux 3=%#ux 6=%#ux 7=%#ux\n",
		      d[0x4C0/4 + 0], d[0x4C0/4 + 1], d[0x4C8/4],
		      d[0x4CC/4], d[0x4C0/4 + 6], d[0x4C0/4 + 7]);
	}
}

/*
 * What the tiler job left behind, so a fragment job that never finishes can
 * be told from a tiler that produced nothing.  The tiler context holds the
 * polygon list pointer the tiler writes; the heap descriptor's bottom moves
 * as it allocates.  For each enabled hierarchy level, print the quad's tile
 * header entry and the first body words: a zero header is a tile with no
 * primitives, and a fragment job waiting for one.
 */
static void
tilerdump(Gpu *g)
{
	u32 *tc, *th, *pl, *h, *b, mask, w, hgt, i, ts, nx, ny, idx;
	u32 hsum, bsum, hsize, off;
	u64 plva, base, bottom, top;
	u8 *heap;

	if(g->drawbuf == nil || g->heapbuf == nil)
		return;
	drvdmacache(DrvInval, g->drawpa, 0x1a000);
	drvdmacache(DrvInval, g->heappa, Heapsize);
	tc = (u32 *)((u8 *)g->drawbuf + 0x94c0);
	th = (u32 *)((u8 *)g->drawbuf + 0x9480);
	plva = (u64)tc[0] | ((u64)tc[1] << 32);
	mask = tc[2] & 0x1fff;
	w = (tc[3] & 0xffff) + 1;
	hgt = (tc[3] >> 16) + 1;
	base = (u64)th[2] | ((u64)th[3] << 32);
	bottom = (u64)th[4] | ((u64)th[5] << 32);
	top = (u64)th[6] | ((u64)th[7] << 32);
	print("gpufs: tiler ctx pl=%#llux mask=%#ux fb=%dx%d heap=%#llux\n",
	      plva, mask, w, hgt, (u64)tc[6] | ((u64)tc[7] << 32));
	print("gpufs: tiler heap base=%#llux bottom=%#llux top=%#llux\n",
	      base, bottom, top);
	if(plva == 0 || (u32)plva < HeapVa ||
	   (u32)plva - HeapVa + 0x200 > Heapsize){
		print("gpufs: tiler no polygon list\n");
		return;
	}
	heap = (u8 *)g->heapbuf + ((u32)plva - HeapVa);
	pl = (u32 *)heap;
	print("gpufs: tiler pl %#ux %#ux %#ux %#ux %#ux %#ux %#ux %#ux\n",
	      pl[0], pl[1], pl[2], pl[3], pl[4], pl[5], pl[6], pl[7]);
	/*
	 * The header offsets above are pan_tiler.c's layout; on Bifrost the
	 * hardware owns the polygon list, so also find where the tiler
	 * actually wrote.  Scan [heap base, bottom) and show the first
	 * non-zero words, plus base/pl/pl+0x40/bottom.
	 */
	{
		u32 nz, firstoff[4], firstval[4];
		u64 span;

		span = bottom - base;
		if(span > Heapsize)
			span = Heapsize;
		nz = 0;
		for(off = 0; off + 4 <= (u32)span; off += 4){
			u32 v = *(u32 *)((u8 *)g->heapbuf + off);

			if(v == 0)
				continue;
			if(nz < 4){
				firstoff[nz] = off;
				firstval[nz] = v;
			}
			nz++;
		}
		print("gpufs: tiler heap nz=%u of %u", nz, (u32)(span/4));
		for(i = 0; i < 4 && i < nz; i++)
			print(" %#ux:%#ux", firstoff[i], firstval[i]);
		print("\n");
		off = (u32)(plva - base);
		print("gpufs: tiler heap at 0 %#ux %#ux 0x8000 %#ux %#ux .40 %#ux %#ux .d200 %#ux %#ux\n",
		      *(u32 *)((u8 *)g->heapbuf + 0),
		      *(u32 *)((u8 *)g->heapbuf + 4),
		      off + 4 <= Heapsize ? *(u32 *)((u8 *)g->heapbuf + off) : 0,
		      off + 8 <= Heapsize ? *(u32 *)((u8 *)g->heapbuf + off + 4) : 0,
		      off + 0x40 + 4 <= Heapsize ? *(u32 *)((u8 *)g->heapbuf + off + 0x40) : 0,
		      off + 0x40 + 8 <= Heapsize ? *(u32 *)((u8 *)g->heapbuf + off + 0x44) : 0,
		      (u32)span >= 0xd200 ? *(u32 *)((u8 *)g->heapbuf + 0xd1f8) : 0,
		      (u32)span >= 0xd200 ? *(u32 *)((u8 *)g->heapbuf + 0xd1fc) : 0);
	}
	hsize = 0x40;
	for(i = 0; i < 13; i++){
		if(!(mask & (1u << i)))
			continue;
		ts = 16u << i;
		nx = (w + ts - 1)/ts;
		ny = (hgt + ts - 1)/ts;
		hsize += nx*ny*8;
	}
	hsize = (hsize + 0x1ff) & ~0x1ffu;	/* body follows the header */
	hsum = 0x40;
	bsum = hsize;
	for(i = 0; i < 13; i++){
		if(!(mask & (1u << i)))
			continue;
		ts = 16u << i;
		nx = (w + ts - 1)/ts;
		ny = (hgt + ts - 1)/ts;
		idx = ((u32)quadx/ts) + ((u32)quady/ts)*nx;
		off = hsum + idx*8;
		h = (u32 *)(heap + off);
		b = (u32 *)(heap + bsum + idx*512);
		if(off + 8 <= hsum + nx*ny*8 &&
		   bsum + idx*512 + 16 <= Heapsize)
			print("gpufs: tiler ts %u tile %u,%u hdr %#ux %#ux body %#ux %#ux %#ux %#ux\n",
			      ts, (u32)quadx/ts, (u32)quady/ts,
			      h[0], h[1], b[0], b[1], b[2], b[3]);
		hsum += nx*ny*8;
		bsum += nx*ny*512;
	}
}

/*
 * Mesa's pan_select_tiler_hierarchy_mask (pan_desc.c:1582-1640): the
 * level covering the whole framebuffer must be enabled, and the finest
 * levels may be dropped to fit the bin budget.  max_levels is
 * GPU_TILER_FEATURES bits 11:8 (pan_props.c:29).  The 64x64 capture's
 * mask 6 (32/64px only) does not cover a 1920x1080 frame.
 */
static u32
tilermask(Gpu *g, u32 w, u32 h)
{
	static u32 def[] = { 0, 0x80, 0x82, 0xa2, 0xaa, 0xea, 0xee, 0xfe };
	u32 levels, last, x, mask;

	levels = (g->tiler >> 8) & 0xf;
	if(levels > 0 && levels < (u32)nelem(def))
		mask = def[levels];
	else
		mask = 0xff;
	x = (w > h ? w : h);
	x = (x + 15) / 16;
	for(last = 0; x != 0; last++)
		x >>= 1;
	if(last > 8)
		mask <<= last - 8;
	return mask;
}

static void
gpudraw(Gpu *g, int mode)
{
	u32 *d, *rt, raw, stat;
	u8 *pool;
	u64 poolpa;
	int r;

	if(mmuinit(g) < 0)
		return;
	softreset(g);
	if(gpupower(g) < 0 || mmuprogram(g) < 0)
		return;

	if(g->drawbuf == nil){
		g->drawbuf = drvdma(&g->d, 0x40000, 4096, &g->drawpa);
		if(g->drawbuf == nil){
			print("gpufs: draw: no pool\n");
			return;
		}
	}
	if(g->heapbuf == nil){
		g->heapbuf = drvdma(&g->d, Heapsize, 4096, &g->heappa);
		if(g->heapbuf == nil){
			print("gpufs: draw: no tiler heap\n");
			return;
		}
	}
	pool = g->drawbuf;
	poolpa = g->drawpa;
	memset(pool, 0, 0x40000);

	/* The 1x sample position and the full-screen triangle. */
	memmove(pool + 0x0000, shader_samples, sizeof shader_samples);
	memmove(pool + 0x8000, shader_verts, sizeof shader_verts);

	/* Framebuffer descriptor followed by its one render target. */
	memmove(pool + 0x9000, shader_fb, sizeof shader_fb);
	memmove(pool + 0x9080, shader_fb_rt, sizeof shader_fb_rt);

	/* Layout: TLS, viewport, the attribute and varying pairs, the
	 * varying data buffer and both draw descriptors. */
	memmove(pool + 0x9100, shader_tls, sizeof shader_tls);
	memmove(pool + 0x9120, shader_vp, sizeof shader_vp);
	memmove(pool + 0x9140, shader_abuf, sizeof shader_abuf);
	memmove(pool + 0x9160, shader_attr, sizeof shader_attr);
	memmove(pool + 0x92a0, shader_vbuf, sizeof shader_vbuf);
	memmove(pool + 0x2040, shader_vary, sizeof shader_vary);
	/* The fragment state is the renderer state followed by one blend
	 * descriptor, which is what enables writes to the render target. */
	memmove(pool + 0x9280, shader_blend, sizeof shader_blend);
	memmove(pool + 0x9380, shader_draw_frag, sizeof shader_draw_frag);
	memmove(pool + 0x9400, shader_draw_vert, sizeof shader_draw_vert);

	/* The job chain, the tiler context and the heap descriptor. */
	memmove(pool + 0x9300, shader_job_ivj, sizeof shader_job_ivj);
	memmove(pool + 0x9480, shader_job_th, sizeof shader_job_th);
	memmove(pool + 0x94c0, shader_job_tc, sizeof shader_job_tc);
	memmove(pool + 0x9580, shader_job_frag, sizeof shader_job_frag);

	if(mode == 9){
		/*
		 * +0x3200, not +0x3100: the quad's vertex binary is 304
		 * bytes at +0x3000 and its IDVS secondary ends at +0x3130,
		 * so the old +0x3100 copy overwrote the secondary's tail
		 * and the fragment job's varying pass raised
		 * INSTR_INVALID_ENC when it reached it.
		 */
		memmove(pool + 0x3200, shader_fillfrag_bin,
		        sizeof shader_fillfrag_bin);
		memmove(pool + 0x9240, shader_fillfrag_rsd,
		        sizeof shader_fillfrag_rsd);
	} else if(mode == 10 || mode == 11){
		memmove(pool + 0x3200, shader_texfrag_bin,
		        sizeof shader_texfrag_bin);
		memmove(pool + 0x9240, shader_texfrag_rsd,
		        sizeof shader_texfrag_rsd);
	} else if(mode == 8){
		memmove(pool + 0x3200, shader_blitfrag_bin,
		        sizeof shader_blitfrag_bin);
		memmove(pool + 0x9240, shader_blitfrag_rsd,
		        sizeof shader_blitfrag_rsd);
	} else {
		memmove(pool + 0x3200, shader_frag_bin,
		        sizeof shader_frag_bin);
		memmove(pool + 0x9240, shader_frag_rsd,
		        sizeof shader_frag_rsd);
	}
	*(u32 *)(pool + 0x9240) = 0xa003200;

	if(mode == 9){
		memmove(pool + 0x3000, shader_fillvert_bin,
		        sizeof shader_fillvert_bin);
		memmove(pool + 0x2000, shader_fillvert_rsd,
		        sizeof shader_fillvert_rsd);
	} else if(mode == 10 || mode == 11){
		memmove(pool + 0x3000, shader_texvert_bin,
		        sizeof shader_texvert_bin);
		memmove(pool + 0x2000, shader_texvert_rsd,
		        sizeof shader_texvert_rsd);
	} else if(mode == 7 || mode == 8){
		memmove(pool + 0x3000, shader_vert1920_bin,
		        sizeof shader_vert1920_bin);
		memmove(pool + 0x2000, shader_vert1920_rsd,
		        sizeof shader_vert1920_rsd);
	} else {
		memmove(pool + 0x3000, shader_vert_bin,
		        sizeof shader_vert_bin);
		memmove(pool + 0x2000, shader_vert_rsd,
		        sizeof shader_vert_rsd);
	}
	*(u32 *)(pool + 0x2000) = 0xa003000;
	/*
	 * A vertex shader with a generic varying has an IDVS secondary
	 * (varying) shader at an offset in the same binary, and the RSD
	 * carries its absolute address.  gpucc leaves both as 0xdeadb0xx
	 * placeholders; only the primary was rebased, so the fragment
	 * job's varying pass jumped to 0xdeadb090 and never completed.
	 */
	{
		u32 *rsd = (u32 *)(pool + 0x2000);

		if((rsd[0x0E] & 0xFFFFF000) == 0xDEADB000)
			rsd[0x0E] = 0xA003000 + (rsd[0x0E] & 0xFFF);
	}

	if(mode == 9 || mode == 10 || mode == 11){
		/*
		 * The position and varying buffer is its own chunk, as the
		 * panfrost/panvk driver allocates PANVK_VARY_BUF_POSITION
		 * and PANVK_VARY_BUF_GENERAL separately from the descriptor
		 * pool (panvk_vX_cmd_draw.c:440-492); draw->position and
		 * the tiler DCD's Position point at it (:1006).
		 */
		if(g->varbuf == nil){
			g->varbuf = drvdma(&g->d, 4096, 4096, &g->varpa);
			if(g->varbuf == nil){
				print("gpufs: draw: no varying buffer\n");
				return;
			}
		}
		if(g->posbuf == nil){
			g->posbuf = drvdma(&g->d, 4096, 4096, &g->pospa);
			if(g->posbuf == nil){
				print("gpufs: draw: no position buffer\n");
				return;
			}
		}
		memset(g->varbuf, 0, 4096);
		memset(g->posbuf, 0, 4096);
		if(mapgpu(g, VarVa, g->varpa, 4096) < 0 ||
		   mapgpu(g, PosVa, g->pospa, 4096) < 0){
			print("gpufs: draw: cannot map the varying buffers\n");
			return;
		}
		/* Two attributes in one buffer, six vertices of varyings. */
		if(mode == 10 || mode == 11){
			memmove(pool + 0x9140, shader_texabuf,
			        sizeof shader_texabuf);
			memmove(pool + 0x9160, shader_texattr,
			        sizeof shader_texattr);
			memmove(pool + 0x92a0, shader_texvbuf,
			        sizeof shader_texvbuf);
			memmove(pool + 0x92b0, shader_texpvbuf,
			        sizeof shader_texpvbuf);
			memmove(pool + 0x2048, shader_texhole,
			        sizeof shader_texhole);
			memmove(pool + 0x2050, shader_texvary,
			        sizeof shader_texvary);
			memmove(pool + 0x2080, shader_texvary,
			        sizeof shader_texvary);
			memmove(pool + 0x9300, shader_texjob_ivj,
			        sizeof shader_texjob_ivj);
		}else{
			memmove(pool + 0x9140, shader_qabuf, sizeof shader_qabuf);
			memmove(pool + 0x9160, shader_qattr, sizeof shader_qattr);
			memmove(pool + 0x92a0, shader_qvbuf, sizeof shader_qvbuf);
			memmove(pool + 0x92b0, shader_pvbuf, sizeof shader_pvbuf);
			memmove(pool + 0x2048, shader_qhole, sizeof shader_qhole);
			memmove(pool + 0x2050, shader_qvary, sizeof shader_qvary);
			memmove(pool + 0x2080, shader_qvary, sizeof shader_qvary);
			memmove(pool + 0x9300, shader_qjob_ivj,
			        sizeof shader_qjob_ivj);
		}
		*(u32 *)(pool + 0x92a0) = (u32)VarVa | 1;	/* general buffer */
		*(u32 *)(pool + 0x92b0) = (u32)PosVa | 1;	/* position buffer */
		*(u32 *)(pool + 0x9380 + 0x10) = (u32)PosVa;	/* tiler DCD position */
		quadverts(pool + 0x8000, mode == 10 || mode == 11);
	}
	print("gpufs: draw mode %d\n", mode);

	d = (u32 *)(pool + 0x9000);

	/* TILER_HEAP at +0x480.  Mesa hands the hardware size/base/bottom/top
	 * and nothing else; the heap is GPU-initialised. */
	d[0x480/4 + 0] = 0;
	d[0x480/4 + 1] = Heapsize;		/* size */
	d[0x480/4 + 2] = (u32)HeapVa;		/* base */
	d[0x480/4 + 3] = (u32)((u64)HeapVa >> 32);
	d[0x480/4 + 4] = (u32)HeapVa;		/* bottom */
	d[0x480/4 + 5] = (u32)((u64)HeapVa >> 32);
	d[0x480/4 + 6] = (u32)((u64)HeapVa + Heapsize);	/* top */
	d[0x480/4 + 7] = (u32)(((u64)HeapVa + Heapsize) >> 32);

	/* Move the framebuffer clear colour off the shader's red, so a red
	 * pixel can only come from the fragment shader. */
	d[0xB0/4 + 0] = 0xff00ff00;
	d[0xB0/4 + 1] = 0xff00ff00;
	d[0xB0/4 + 2] = 0xff00ff00;
	d[0xB0/4 + 3] = 0xff00ff00;

	/* TILER_CONTEXT at +0x4c0: the tiler writes polygon_list itself. */
	d[0x4C0/4 + 0] = 0;
	d[0x4C0/4 + 1] = 0;

	/* Fresh exception status for both job headers. */
	d[0x300/4] = 0;
	d[0x580/4] = 0;

	/* The descriptor region is one contiguous 2 MiB page-table entry. */
	memset(g->heapbuf, 0, Heapsize);
	if(mapgpu(g, 0xa000000, poolpa, 0x1a000) < 0 ||
	   mapgpu(g, HeapVa, g->heappa, Heapsize) < 0){
		print("gpufs: draw: cannot map the replay pool\n");
		return;
	}
	if(mmucmd(g, AsCmdFlushMem) < 0 || mmucmd(g, AsCmdUpdate) < 0){
		print("gpufs: draw: mmu update failed\n");
		return;
	}
	/*
	 * Modes 6-9 all render into the scanout.  Mode 9 was missing here,
	 * so it kept the static blob's render target -- pool+0x4000, the
	 * 64x64 test buffer, stride 256 -- and every quad was drawn and
	 * cleared there: the scanout never changed and the "draw pixel" line
	 * read the clear colour.  The nested 7/8/9 block below was already
	 * setting a 1920x1080 bound, on a 64x64 target.
	 */
	if(mode == 6 || mode == 7 || mode == 8 || mode == 9 || mode == 10 ||
	   mode == 11){
		Fbinfo fi;
		u64 fva, fpa;
		u32 fstride, fw, fh;

		if(mode == 11){
			/*
			 * Off-screen submit surface: the render target is a
			 * cached DMA surface of surfw x surfh, not the
			 * scanout.  Only the render-target base and row
			 * stride (v7.xml "RGB Render Target": Writeback
			 * Buffer Base at 8:0, Row Stride at 2:0 of its RT
			 * Buffer; pan_desc.c pan_emit_rt packs them) and the
			 * framebuffer size (v7.xml "Framebuffer Parameters":
			 * Width/Height at 8:0, packed by pan_emit_fbd) change.
			 */
			fw = surfw - 1;
			fh = surfh - 1;
			fstride = surfw * 4;
			fva = SurfVa;
			fpa = g->surfpa;
			if(mapgpu(g, SurfVa, g->surfpa, g->surflen) < 0){
				print("gpufs: draw: cannot map the surface\n");
				return;
			}
		}else{
			if(fbinfo(&fi) < 0){
				print("gpufs: draw: no scanout buffer\n");
				return;
			}
			if(mapgpu(g, FbVa, fi.pa, fi.size) < 0){
				print("gpufs: draw: cannot map the scanout buffer\n");
				return;
			}
			fw = 1919;
			fh = 1079;
			fstride = fi.stride;
			fva = FbVa;
			fpa = fi.pa;
		}
		/* Render target base at FBD+0x80+0x20, row stride at +0x28. */
		d[0xA0/4] = (u32)fva;
		d[0xA4/4] = 0;
		d[0xA8/4] = fstride;
		if(mode == 7 || mode == 8 || mode == 9 || mode == 10 || mode == 11){
			u32 wh = fw | (fh << 16);
			d[8] = wh;			/* FBD width/height */
			d[10] = wh;			/* bound max */
			d[0x4CC/4] = wh;		/* tiler context fb size */
			/*
			 * Tiler context word 2 (v7.xml:1306-1310:
			 * Hierarchy Mask start 2:0 + Sample Pattern
			 * 2:13), not word 1, which is the high half of
			 * the Polygon List pointer.
			 */
			d[0x4C8/4] = (d[0x4C8/4] & ~0x1fffu) |
			             tilermask(g, fw + 1, fh + 1);
			d[0x5A0/4 + 1] = (fw >> TileShift) |
			                 ((fh >> TileShift) << 16);
			d[0x13C/4] = wh;		/* viewport scissor max */
			if(mode == 9 || mode == 10 || mode == 11){
				u32 tx = (u32)(quadx >> TileShift);

				if(mode == 11){
					print("gpufs: draw surf target %#llux pa %#llux stride %ud rect %d,%d %udx%ud src %#llux\n",
					      fva, fpa, fstride, quadx, quady,
					      quadw, quadh, SrcVa);
					print("gpufs: draw surf tex blend opaque\n");
				}else if(mode == 10){
					print("gpufs: draw quad tex target %#llux pa %#llux stride %ud rect %d,%d %udx%ud src %#llux tex %d,%d %udx%ud\n",
					      FbVa, fi.pa, fi.stride, quadx, quady,
					      quadw, quadh, SrcVa,
					      (int)(quadu0*64), (int)(quadv0*64),
					      (int)(quadu1*64) - (int)(quadu0*64),
					      (int)(quadv1*64) - (int)(quadv0*64));
					print("gpufs: draw quad tex blend opaque\n");
				}else{
					print("gpufs: draw quad target %#llux pa %#llux stride %ud rect %d,%d %udx%ud\n",
					      FbVa, fi.pa, fi.stride, quadx, quady,
					      quadw, quadh);
					print("gpufs: draw quad blend %s src %#ux",
					      quadblend ? "alpha" : "opaque", quadc0);
					if(quadblend)
						print(" dst %#ux", quaddst);
					print("\n");
				}
				/*
				 * The tiler bins a 64x64 quad at the 2048px
				 * hierarchy level (the 32px level is too
				 * small), so the fragment job's 16px bound
				 * has no polygon and only applies the
				 * render-target clear to its tiles unless
				 * the varying pass draws it.  The clear is
				 * the tilebuffer's initial colour: black for
				 * an opaque quad (the shader writes the
				 * quad colour), the destination for a
				 * blended one.
				 */
				{
					u32 clr = quadblend ? quaddst : 0;

					d[0xB0/4 + 0] = clr;
					d[0xB0/4 + 1] = clr;
					d[0xB0/4 + 2] = clr;
					d[0xB0/4 + 3] = clr;
				}
				if(quadblend){
					/*
					 * src-alpha / one-minus-src-alpha,
					 * packed from v7.xml:497-534 and
					 * 574-599: A=Dest, B=Src-Minus-
					 * Dest, C=Src-Alpha gives
					 * D + (S - D)*Sa = S*Sa + D*(1-Sa).
					 * Load destination is what makes the
					 * tile carry D; the opaque capture's
					 * words have it clear.  pan_blend.c
					 * packs the same equation.
					 */
					u32 *bl = (u32 *)(pool + 0x9280);

					bl[0] = 0x201;		/* load dest, enable */
					bl[1] = 0xf0503503;	/* RGB/alpha fn, mask 15 */
					bl[2] = 0x5a;		/* fixed fn, 4 comps */
					bl[3] = 0xed000;	/* R8G8B8A8 <- F16 */
				}
				/*
				 * Cull both faces in the tiler's draw (DRAW
				 * bits 6/7, v7.xml:655-657; panvk sets them
				 * in panvk_emit_tiler_dcd, panvk_vX_cmd_
				 * draw.c:1003-1005).  The tiler produced one
				 * of the two triangles and the fragment
				 * shader read the position varying (z=0.5,
				 * w=1 -> 0x80ffff) over that half; with no
				 * primitive the job only applies the clear,
				 * so the whole quad is the colour.
				 */
				u32 ty = (u32)(quady >> TileShift);
				u32 mx = (u32)((quadx + quadw - 1) >> TileShift);
				u32 my = (u32)((quady + quadh - 1) >> TileShift);
				u32 px0 = (u32)quadx | ((u32)quady << 16);
				u32 px1 = (u32)(quadx + quadw - 1) |
				          ((u32)(quady + quadh - 1) << 16);

				/* The quad is the scissor as well as the
				 * geometry: quadverts puts its corners at
				 * the rect and this clips anything the
				 * vertex transform would spill. */
				d[0x138/4] = px0;
				d[0x13C/4] = px1;
				/*
				 * The frame bound is the quad too, in pixels
				 * and in tiles.  The fragment job clears and
				 * writes back every tile it is told to touch,
				 * so a full-frame bound repainted the whole
				 * scanout with the FBD clear colour and ran
				 * out of time doing it; the job now touches
				 * the quad's tiles only and the rest of the
				 * screen keeps what is in it.
				 */
				d[9] = px0;			/* bound min, pixels */
				d[10] = px1;			/* bound max, pixels */
				d[0x5A0/4 + 0] = tx | (ty << 16);	/* bound min, tiles */
				d[0x5A0/4 + 1] = mx | (my << 16);	/* bound max, tiles */
				print("gpufs: draw quad bound px %d,%d..%d,%d tiles %d,%d..%d,%d\n",
				      quadx, quady, quadx + quadw - 1,
				      quady + quadh - 1, (int)tx, (int)ty,
				      (int)mx, (int)my);
				fbddump(g, d, (u32 *)(pool + 0x2000));
			}
		}
		print("gpufs: draw target %s %#llux stride %ud %s\n",
		      mode == 11 ? "surface" : "scanout", fva, fstride,
		      (mode == 7 || mode == 8 || mode == 9 || mode == 10 ||
		       mode == 11) ? "full" : "64x64");
	}
	if(mode == 8 || mode == 10 || mode == 11){
		u32 *src;
		u64 srcpa;
		u32 sw, sh;
		/* Descriptors live in the page that used to hold the test
		 * render target: surf at 0xa004000, texture at 0xa004100,
		 * sampler at 0xa004200.  The textured quad uses the pack
		 * gpucc -t generated; the blit uses the capture's. */
		if(mode == 10 || mode == 11){
			memmove(pool + 0x4000, shader_texsurf,
			        sizeof shader_texsurf);
			memmove(pool + 0x4100, shader_texdesc,
			        sizeof shader_texdesc);
			memmove(pool + 0x4200, shader_texsamp,
			        sizeof shader_texsamp);
		}else{
			memmove(pool + 0x4000, shader_surf, sizeof shader_surf);
			memmove(pool + 0x4100, shader_tex, sizeof shader_tex);
			memmove(pool + 0x4200, shader_samp, sizeof shader_samp);
		}

		if(g->blitsrcpa != 0){
			/* A caller-supplied surface: present it full-screen. */
			srcpa = g->blitsrcpa;
			sw = g->blitw;
			sh = g->blith;
		}else{
			/* Self-contained test: 64x64 quadrant source. */
			if(g->srcbuf == nil){
				g->srcbuf = drvdma(&g->d, 0x4000, 4096, &g->srcpa);
				if(g->srcbuf == nil){
					print("gpufs: draw: no source surface\n");
					return;
				}
			}
			srcpa = g->srcpa;
			sw = sh = 64;
			src = g->srcbuf;
			for(u32 y = 0; y < 64; y++)
				for(u32 x = 0; x < 64; x++)
					src[y * 64 + x] = (x < 32) ?
						(y < 32 ? 0xffff0000 : 0xff00ff00) :
						(y < 32 ? 0xff0000ff : 0xffffffff);
			drvdmacache(DrvClean, srcpa, 0x4000);
		}
		if(mapgpu(g, SrcVa, srcpa, (u64)sw*sh*4) < 0){
			print("gpufs: draw: cannot map the source\n");
			return;
		}
		*(u32 *)(pool + 0x4000) = (u32)SrcVa;	/* surface pointer */
		*(u32 *)(pool + 0x4004) = 0;
		*(u32 *)(pool + 0x4008) = sw * 4;	/* row stride */
		*(u32 *)(pool + 0x400c) = sw * sh * 4;	/* surface stride */
		*(u16 *)(pool + 0x4104) = sw - 1;	/* texture width */
		*(u16 *)(pool + 0x4106) = sh - 1;	/* texture height */
		*(u32 *)(pool + 0x4110) = 0xa004000;	/* texture surfaces */
		*(u32 *)(pool + 0x4114) = 0;
		d[0x380/4 + 8] = 0xa004100;		/* fragment Textures */
		d[0x380/4 + 9] = 0;
		d[0x380/4 + 10] = 0xa004200;		/* fragment Samplers */
		d[0x380/4 + 11] = 0;
		if(mode == 10 || mode == 11){
			u32 *t = (u32 *)(pool + 0x4100);
			u32 *sf = (u32 *)(pool + 0x4000);
			u32 *sm = (u32 *)(pool + 0x4200);
			int i;

			print("gpufs: fbd texdesc tex");
			for(i = 0; i < 8; i++)
				print(" %#ux", t[i]);
			print(" surf");
			for(i = 0; i < 4; i++)
				print(" %#ux", sf[i]);
			print(" samp");
			for(i = 0; i < 8; i++)
				print(" %#ux", sm[i]);
			print("\n");
			print("gpufs: fbd texdraw tex=%#ux samp=%#ux\n",
			      d[0x380/4 + 8], d[0x380/4 + 10]);
		}else if(g->blitsrcpa != 0)
			print("gpufs: draw blit src %#llux %ud x %ud va %#llux\n",
			      srcpa, sw, sh, SrcVa);
		else
			print("gpufs: draw blit src %#llux tex 0xa004100 samp 0xa004200\n",
			      SrcVa);
	}
	drvdmacache(DrvClean, poolpa, 0x1a000);
	drvdmacache(DrvClean, g->heappa, Heapsize);
	/*
	 * The position and varying chunks are cached (drvdma allocates
	 * "cached"); the CPU zeroes them above, and the GPU's IDVS then
	 * writes them.  Without the clean, a dirty line from the zeroing can
	 * be written back after the IDVS has written, so the position buffer
	 * loses its tail or the varying buffer goes back to zero -- run 21
	 * showed four of six vertices and an all-zero varying buffer with
	 * both jobs reporting PASS.  The pool and the heap are cleaned for
	 * the same reason; these two were the only CPU-written chunks left
	 * out.
	 */
	if(mode == 9 || mode == 10 || mode == 11){
		drvdmacache(DrvClean, g->varpa, 4096);
		drvdmacache(DrvClean, g->pospa, 4096);
		print("gpufs: fbd dma clean pool=%#llux heap=%#llux var=%#llux pos=%#llux",
		      g->drawpa, g->heappa, g->varpa, g->pospa);
		if(mode == 11)
			print(" surface=%#llux+%#llud", g->surfpa, g->surflen);
		print("\n");
	}

	r = submitat(g, 1, 0xa009300, 0x87b00, &raw, &stat);
	print("gpufs: draw tiler %s raw %#ux js %#ux(%s) as %#ux addr %#llux\n",
	      r == 0 ? "PASS" : (r == -1 ? "FAIL" : "TIMEOUT"), raw, stat, jsname(stat),
	      drd(&g->d, ASOFF(0, 0x1c)),
	      ((u64)drd(&g->d, ASOFF(0, 0x24)) << 32) | drd(&g->d, ASOFF(0, 0x20)));
	if((mode == 9 || mode == 10 || mode == 11) && r == 0){
		u32 *pb;
		int i;

		drvdmacache(DrvInval, g->pospa, 4096);
		drvdmacache(DrvInval, g->varpa, 4096);
		pb = g->posbuf;
		print("gpufs: fbd posttiler pos");
		for(i = 0; i < 24; i++)
			print(" %#ux", pb[i]);
		print("\n");
		pb = g->varbuf;
		print("gpufs: fbd posttiler var");
		for(i = 0; i < 12; i++)
			print(" %#ux", pb[i]);
		print("\n");
		tilerdump(g);
	}

	r = submitat(g, 0, 0xa009580, 0x87b00, &raw, &stat);
	print("gpufs: draw frag %s raw %#ux js %#ux(%s) as %#ux addr %#llux\n",
	      r == 0 ? "PASS" : (r == -1 ? "FAIL" : "TIMEOUT"), raw, stat, jsname(stat),
	      drd(&g->d, ASOFF(0, 0x1c)),
	      ((u64)drd(&g->d, ASOFF(0, 0x24)) << 32) | drd(&g->d, ASOFF(0, 0x20)));

	if(mode == 9 || mode == 10 || mode == 11){
		/* The IDVS varying pass writes buffer 0 at 0xa019000. */
		if(r == 0){
			u32 *vv;
			int i;

			drvdmacache(DrvInval, g->varpa, 4096);
			vv = (u32 *)g->varbuf;
			print("gpufs: fbd vary");
			for(i = 0; i < 12; i++)
				print(" %#ux", vv[i]);
			print("\n");
		}
		return;		/* the scanout is the target: quadtest reads it */
	}
	/*
	 * The 64x64 test target lives in the pool; modes 6 and up render
	 * into the scanout, which is read back through /dev/display/data
	 * (the peek verb), not from the pool.
	 */
	if(mode < 6){
		drvdmacache(DrvInval, poolpa + 0x4000, 0x4000);
		rt = (u32 *)(pool + 0x4000);
		print("gpufs: draw pixel %#ux %#ux (row 1 %#ux, row 63 %#ux)\n",
		      rt[0], rt[1], rt[64], rt[63 * 64]);
	}
}

/*
 * Map a physical range at va with 4 KiB leaves under 2 MiB tables.
 *
 * Mali LPAE tables hold 512 *64-bit* descriptors, so the level-3 pages must
 * be filled as u64.  Filling them as u32 writes half-width, double-spaced
 * entries: each hardware descriptor then covers 8 KiB of VA pointing at a
 * page twice as far along in PA, and the table only covers half the range.
 */
/*
 * Level-3 tables for one mapped VA range.  mapgpu allocates a chunk for
 * the range's tables; the draw path maps the same handful of ranges on
 * every draw, so keeping the chunk per VA reuses it.  Allocating afresh
 * on every call leaked a chunk (and a process segment) per mapping and
 * exhausted the segment table on the ninth draw of a run.
 */
typedef struct Ptab Ptab;
struct Ptab {
	u64	va;		/* 2 MiB aligned range base */
	int	n;		/* level-3 tables in each chunk */
	u64	pa;		/* chunk installed by the last map */
	u64	oldpa;		/* chunk installed by the map before; freed next */
	void	*cpu;		/* mapping of pa */
};
enum { Maxptab = 8 };
static Ptab ptab[Maxptab];
static int nptab;

static int
mapgpu(Gpu *g, u64 va, u64 pa, u64 size)
{
	u64 newpa, off;
	u64 *l3;
	void *newcpu;
	int i, j, n, l2;
	Ptab *pt;

	if(va & (2*1024*1024 - 1))
		return -1;
	n = (size + 2*1024*1024 - 1) / (2*1024*1024);
	l2 = (va >> 21) & 0x1ff;
	if(n <= 0 || n > 8 || l2 + n > 512 || size > FbMaxPages*4096)
		return -1;
	pt = nil;
	for(i = 0; i < nptab; i++)
		if(ptab[i].va == va){
			pt = &ptab[i];
			break;
		}
	if(pt == nil){
		if(nptab == Maxptab)
			return -1;
		pt = &ptab[nptab++];
		memset(pt, 0, sizeof *pt);
		pt->va = va;
	}
	if(pt->n != n){
		/* The size class changed: drop both generations and their
		 * PTEs before installing a table of the new size. */
		for(j = 0; j < pt->n; j++)
			g->pt2[l2 + j] = 0;
		if(pt->oldpa != 0)
			drvdmafree(pt->oldpa, (u64)pt->n*4096);
		if(pt->pa != 0)
			drvdmafree(pt->pa, (u64)pt->n*4096);
		pt->pa = pt->oldpa = 0;
		pt->cpu = nil;
		pt->n = n;
	}
	/* Build the replacement table before touching the live PTE. */
	newcpu = drvdma(&g->d, 4096*n, 4096, &newpa);
	if(newcpu == nil)
		return -1;
	for(i = 0; i < n; i++){
		l3 = (u64 *)((u8 *)newcpu + i*4096);
		memset(l3, 0, 4096);
		g->pt2[l2 + i] = tablepte(newpa + i*4096);
		for(j = 0; j < 512; j++){
			off = (u64)i*2*1024*1024 + (u64)j*4096;
			if(off >= size)
				break;
			l3[j] = pagepte(pa + off);
		}
		drvdmacache(DrvClean, newpa + i*4096, 4096);
	}
	drvdmacache(DrvClean, g->l2pa, 4096);
	/*
	 * The PTEs now point at the new table.  Retire the generation
	 * before the previous one: it was replaced a map ago, after that
	 * map's MMU update and the job that used it, so nothing can still
	 * walk it.  The immediately previous table stays as the second
	 * generation, so a walk either side of the update always finds a
	 * valid table; at most two chunks are live per VA.
	 */
	if(pt->oldpa != 0)
		drvdmafree(pt->oldpa, (u64)n*4096);
	pt->oldpa = pt->pa;
	pt->pa = newpa;
	pt->cpu = newcpu;
	return 0;
}

/* Read a few words back out of the scanout buffer through /dev/display/data. */
static void
fbpeek(u64 off)
{
	u32 v[4];
	int fd, n;

	v[0] = v[1] = v[2] = v[3] = 0;
	fd = open("/dev/display/data", OREAD);
	if(fd < 0){
		print("gpufs: peek offset %llud: cannot open: %r\n", off);
		return;
	}
	n = pread(fd, v, sizeof v, off);
	close(fd);
	print("gpufs: peek %llud n %d: %#ux %#ux %#ux %#ux\n",
	      off, n, v[0], v[1], v[2], v[3]);
}

/*
 * A full-screen source for the blit test: a gradient that makes the
 * presentation direction and the scaling obvious on the panel.
 */
static int
blittest(Gpu *g, u64 *pa, u32 *w, u32 *h)
{
	u32 x, y;

	if(g->presentbuf == nil){
		g->presentbuf = drvdma(&g->d, 1920*1080*4, 4096,
				       &g->presentpa);
		if(g->presentbuf == nil)
			return -1;
	}
	for(y = 0; y < 1080; y++)
		for(x = 0; x < 1920; x++)
			((u32 *)g->presentbuf)[y*1920 + x] =
				0xff000000 | ((x*255/1919) << 16) |
				((y*255/1079) << 8);
	drvdmacache(DrvClean, g->presentpa, 1920*1080*4);
	*pa = g->presentpa;
	*w = 1920;
	*h = 1080;
	return 0;
}

static void
gpuclr(Gpu *g, u32 color, u32 cw, u32 ch, int tiled, u32 cfgarg, int local,
       int rx, int ry)
{
	Fbinfo fi;
	u32 *fbd, *rt, *job, *pl, *sl, raw, cfg;
	u64 fbdesc, fbdva, rtva, slva, hva;
	int i, slot = 0, done, err;
	u32 tw, th, bminx, bminy, bmaxx, bmaxy;

	USED(tiled);
	if(fbinfo(&fi) < 0){
		print("gpufs: clear: no scanout buffer\n");
		return;
	}
	if(rx < 0 || ry < 0 || (u32)rx >= fi.width || (u32)ry >= fi.height ||
	   rx + (int)(cw ? cw : fi.width) > (int)fi.width ||
	   ry + (int)(ch ? ch : fi.height) > (int)fi.height){
		rx = 0;
		ry = 0;
		cw = 0;
		ch = 0;
	}
	if(cw == 0 || ch == 0 || local){
		cw = cw ? cw : fi.width;
		ch = ch ? ch : fi.height;
	}
	if(local){
		fi.width = cw;
		fi.height = ch;
	}
	if(local){
		bminx = 0;
		bminy = 0;
	}
	else{
		bminx = (u32)rx;
		bminy = (u32)ry;
	}
	bmaxx = bminx + cw - 1;
	bmaxy = bminy + ch - 1;
	print("gpufs: clear pa %#llux size %#llux %ud x %ud stride %ud rect %d,%d %ud x %ud\n",
	      fi.pa, fi.size, fi.width, fi.height, fi.stride, rx, ry, cw, ch);

	if(mmuinit(g) < 0)
		return;
	softreset(g);
	if(gpupower(g) < 0 || mmuprogram(g) < 0)
		return;
	if(local){
		if(g->locbuf == nil){
			g->locbuf = drvdma(&g->d, 65536, 4096, &g->locpa);
			if(g->locbuf == nil){
				print("gpufs: clear: no local buffer\n");
				return;
			}
		}
		memset(g->locbuf, 0xee, 65536);
		/* Cached chunk: the clear writes it, so the CPU's 0xee pattern
		 * must not still be a dirty line when the job runs. */
		drvdmacache(DrvClean, g->locpa, 65536);
		if(mapgpu(g, LocalVa, g->locpa, 65536) < 0){
			print("gpufs: clear: cannot map local buffer\n");
			return;
		}
		fi.width = cw ? cw : 64;
		fi.height = ch ? ch : 64;
	}else if(mapgpu(g, FbVa, fi.pa, fi.size) < 0){
		print("gpufs: clear: cannot map scanout buffer\n");
		return;
	}
	if(mmucmd(g, AsCmdFlushMem) < 0 || mmucmd(g, AsCmdUpdate) < 0){
		print("gpufs: clear: mmu update failed\n");
		return;
	}

	memset(g->job, 0, 4096);
	memset(g->data, 0, 4096);

	/*
	 * Two layouts.  Modes 0 and 1 pack the framebuffer descriptor at the
	 * start of the job page with the job header at +0xc0.  Mode 2 gives
	 * the descriptor its own page at DataVa and starts the job at the
	 * head of the job page, which is how Linux lays the same chain out.
	 */
	if(local == 2){
		fbd = g->data;
		fbdva = DataVa;
		slva = DataVa + 0x400;
		hva = JobVa;
	}else{
		fbd = g->job;
		fbdva = JobVa;
		slva = DataVa;
		hva = JobVa + 0xc0;
	}
	rtva = local ? LocalVa : FbVa;

	/* Sample-locations table: (0,0) then 31 copies of (-128,-128). */
	sl = (u32 *)((u8 *)g->data + (local == 2 ? 0x400 : 0));
	for(i = 0; i < 32; i++)
		sl[i] = i == 0 ? 0 : 0x8080;
	drvdmacache(DrvClean, g->datapa, 4096);

	/* Framebuffer parameters, 64 bytes. */
	fbd[0] = 0;				/* pre/post frame: never */
	fbd[4] = (u32)slva;
	fbd[5] = (u32)(slva >> 32);
	fbd[8] = (fi.width - 1) | ((fi.height - 1) << 16);
	fbd[9] = bminx | (bminy << 16);		/* bound min */
	fbd[10] = bmaxx | (bmaxy << 16);	/* bound max */
	/* log2(1 sample), single pattern, MINUS_180_IN_0_OUT, log2(256),
	 * no downsample, rt_count-1, cbuf_alloc >> 10. */
	fbd[11] = (0 << 0) | (0 << 3) | (2 << 6) | (8 << 9) |
		  (0 << 13) | (0 << 16) | (0 << 19) | (1 << 24);
	/* Z internal format is D24 (1) even with no depth buffer; Linux's
	 * captured FBD has 0x00010000 here.  No ZS enables, no CRC. */
	fbd[12] = 1 << 16;
	fbd[13] = 0;				/* z clear */
	fbd[14] = 0;				/* tiler */
	fbd[15] = 0;

	/* Colour render target at 0x80, linear.  The captured Linux FBD
	 * uses row stride = width*4 and surface stride 0. */
	rt = fbd + 0x80/4;
	rt[0] = (1 << 26);			/* internal format R8G8B8A8 */
	rt[1] = (1 << 0) |			/* write enable */
		(19 << 3) |			/* writeback R8G8B8A8 */
		(2 << 8) |			/* block format linear */
		(0 << 12) |			/* single sample */
		(0 << 14) |			/* sRGB */
		(1 << 15) |			/* dithering */
		(1672 << 16) |			/* swizzle RGBA */
		(1 << 31);			/* clean tile write */
	rt[8] = (u32)rtva;
	rt[9] = (u32)(rtva >> 32);
	/* Row stride: the local scratch buffer is tight, the scanout buffer
	 * is not, so a partial clear must keep the real stride. */
	rt[10] = local ? (u32)cw * 4 : (u32)fi.stride;
	rt[11] = 0;				/* surface stride */
	rt[12] = color;
	rt[13] = color;
	rt[14] = color;
	rt[15] = color;

	/* Fragment job: header then payload, 64 bytes. */
	job = g->job + (local == 2 ? 0 : 0xc0/4);
	fbdesc = fbdva | 1;			/* type=1, no CRC, 1 RT */
	job[4] = 1 | (9 << 1) | (1 << 16);	/* is64b, FRAGMENT, index 1 */
	job[6] = 0;
	job[7] = 0;
	pl = job + 8;
	/* The job walks tiles, so the payload range is in 16x16 tiles. */
	tw = (bmaxx >> TileShift) - (bminx >> TileShift) + 1;
	th = (bmaxy >> TileShift) - (bminy >> TileShift) + 1;
	pl[0] = (bminx >> TileShift) | ((bminy >> TileShift) << 16);
	pl[1] = ((bmaxx >> TileShift) | ((bmaxy >> TileShift) << 16));
	pl[2] = (u32)fbdesc;
	pl[3] = (u32)(fbdesc >> 32);
	pl[4] = 0;
	pl[5] = 0;
	pl[6] = 0;
	pl[7] = 0;

	drvdmacache(DrvClean, g->jobpa, 4096);
	drvdmacache(DrvClean, g->datapa, 4096);
	gpucacheflush(g);

	/* Linux's post-submit JS0_CONFIG reads back 0x7b00: AS 0,
	 * pri 8, start/end clean+invalidate, flush reduction and the
	 * job-chain flag. */
	cfg = cfgarg ? cfgarg : 0x87b00;
	/* Linux re-enables the address space for every job. */
	if(mmuprogram(g) < 0)
		print("gpufs: clear: mmu re-enable failed\n");
	drw(&g->d, JobIntClear, 0x70007);
	drw(&g->d, JobIntMask, 0x70007);
	drw(&g->d, JSOFF(slot, JsHeadLo), (u32)hva);
	drw(&g->d, JSOFF(slot, JsHeadHi), (u32)(hva >> 32));
	drw(&g->d, JSOFF(slot, JsAffinityLo), 1);
	drw(&g->d, JSOFF(slot, JsAffinityHi), 0);
	drw(&g->d, JSOFF(slot, JsConfig), cfg);
	drw(&g->d, JSOFF(slot, JsFlushId), drd(&g->d, GpuLatestFlush));
	drw(&g->d, JSOFF(slot, JsCommand), 1);

	done = err = 0;
	raw = 0;
	for(i = 0; i < 1000; i++){
		raw = drd(&g->d, JobIntRawstat);
		if(raw & (1 << slot)){ done = 1; break; }
		if(raw & (1 << (slot + 16))){ err = 1; break; }
		sleep(1);
	}
	drw(&g->d, JobIntClear, (1 << slot) | (1 << (slot + 16)));
	if(!done)
		gpurecover(g);
	print("gpufs: clear tiles %ud x %ud stride %ud %s raw %#ux js %#ux(%s) as %#ux addr %#llux\n",
	      tw, th, rt[10], done ? "PASS" : (err ? "FAIL" : "TIMEOUT"), raw,
	      drd(&g->d, JSOFF(slot, JsStatus)), jsname(drd(&g->d, JSOFF(slot, JsStatus))),
	      drd(&g->d, ASOFF(0, 0x1c)),
	      ((u64)drd(&g->d, ASOFF(0, 0x24)) << 32) | drd(&g->d, ASOFF(0, 0x20)));
	if(local){
		u32 *lw = g->locbuf;
		drvdmacache(DrvInval, g->locpa, 65536);
		print("gpufs: local pixel %#ux %s (also %#ux %#ux, last row %#ux)\n",
		      lw[0], lw[0] == color ? "PASS" : "FAIL",
		      lw[1], lw[cw],
		      lw[(ch - 1) * cw]);
	}
	if(!done){
		print("gpufs: fbd %#llux", fbdva);
		for(i = 0; i < 16; i++)
			print(" %#ux", fbd[i]);
		print("\ngpufs: rt %#llux", rtva);
		for(i = 0; i < 16; i++)
			print(" %#ux", rt[i]);
		print("\ngpufs: job %#llux", hva);
		for(i = 0; i < 16; i++)
			print(" %#ux", job[i]);
		print("\n");
	}
}

/*
 * Print the scanout as runs, so a serial log carries a picture: "FBD w h
 * stride", then "FBR y x count 0xVALUE" per run, then "FBD END".  A black
 * screen is one line per row; a noisy frame stops at a fixed number of runs
 * rather than flooding the console, and says so.  No pixel is printed except
 * where a run breaks.
 */
enum { Fbdmaxrun = 20000 };

static void
fbdump(void)
{
	Fbinfo fi;
	u32 *row;
	int fd, n, runs, x, y, k;
	u32 v;
	u64 off;

	if(fbinfo(&fi) < 0){
		print("gpufs: fbdump: no scanout buffer\n");
		return;
	}
	fd = open("/dev/display/data", OREAD);
	if(fd < 0){
		print("gpufs: fbdump: %r\n");
		return;
	}
	row = malloc(fi.stride);
	if(row == nil){
		close(fd);
		print("gpufs: fbdump: no memory\n");
		return;
	}
	print("FBD %ud %ud %ud\n", fi.width, fi.height, fi.stride);
	runs = 0;
	for(y = 0; y < (int)fi.height && runs < Fbdmaxrun; y++){
		off = (u64)y * fi.stride;
		n = pread(fd, row, fi.stride, off);
		if(n != (int)fi.stride){
			print("gpufs: fbdump: row %d: %r\n", y);
			break;
		}
		for(x = 0; x < (int)fi.width && runs < Fbdmaxrun; x = k){
			v = row[x];
			for(k = x + 1; k < (int)fi.width && row[k] == v; k++)
				;
			print("FBR %d %d %d %#ux\n", y, x, k - x, v);
			runs++;
		}
	}
	close(fd);
	free(row);
	if(runs >= Fbdmaxrun)
		print("FBD TRUNC\n");
	print("FBD END\n");
}

/*
 * The quad self-check: one full-screen clear (the job that used to time out)
 * and four solid quads whose colours differ per channel, each read back from
 * the scanout.  A red quad that reads back yellow names the channel bug
 * without a second run.
 */
static int
fbword(u64 off, u32 *v)
{
	int fd, n;
	u32 b[4];

	fd = open("/dev/display/data", OREAD);
	if(fd < 0)
		return -1;
	n = pread(fd, b, sizeof b, off);
	close(fd);
	if(n != sizeof b)
		return -1;
	*v = b[0];
	return 0;
}

/*
 * The blend the fixed-function descriptor describes, in the same integer
 * arithmetic the 8-bit conversion rounds with: src*Sa + dst*(1-Sa).
 */
static u32
blendover(u32 src, u32 dst)
{
	u32 sa, out;
	int sh;

	sa = (src >> 24) & 0xff;
	out = 0;
	for(sh = 16; sh >= 0; sh -= 8){
		u32 sc, dc;

		sc = (src >> sh) & 0xff;
		dc = (dst >> sh) & 0xff;
		out |= ((sc*sa + dc*(255 - sa) + 127)/255) << sh;
	}
	return out;
}

/* The three colour channels within tol of each other; X is not compared. */
static int
near(u32 a, u32 b, int tol)
{
	int sh, d;

	for(sh = 16; sh >= 0; sh -= 8){
		d = (int)((a >> sh) & 0xff) - (int)((b >> sh) & 0xff);
		if(d > tol || d < -tol)
			return 0;
	}
	return 1;
}

/*
 * The colour of a texel of the 64x64 four-quadrant source the blit samples:
 * x < 32 and y < 32 red, y < 32 blue, y >= 32 green, else white.
 */
static u32
texquadcol(int tx, int ty)
{
	if(ty < 32)
		return tx < 32 ? 0x00ff0000 : 0x000000ff;
	return tx < 32 ? 0x0000ff00 : 0x00ffffff;
}

/*
 * Draw the source rectangle (u0,v0)+(uw,vh) texels of the 64x64 texture
 * into a w x w screen rectangle at x,y, read the four destination quarters
 * back and compare them with the source texels they sample.  This is the
 * arbitrary-rect blit: the destination rect comes from the quad geometry,
 * the source rect from the per-vertex UVs.
 */
static void
textest(Gpu *g, Fbinfo *fi, int x, int y, int w,
        int u0, int v0, int uw, int vh, int *ok)
{
	int qx[4], qy[4], k;
	u32 got[4], expect[4], v;

	quadx = x;
	quady = y;
	quadw = quadh = w;
	quadu0 = u0 / 64.0;
	quadv0 = v0 / 64.0;
	quadu1 = (u0 + uw) / 64.0;
	quadv1 = (v0 + vh) / 64.0;
	gpudraw(g, 10);
	qx[0] = x + w/4;	qy[0] = y + w/4;	/* TL */
	qx[1] = x + 3*w/4;	qy[1] = y + w/4;	/* TR */
	qx[2] = x + w/4;	qy[2] = y + 3*w/4;	/* BL */
	qx[3] = x + 3*w/4;	qy[3] = y + 3*w/4;	/* BR */
	for(k = 0; k < 4; k++){
		double fx = (k == 1 || k == 3) ? 0.75 : 0.25;
		double fy = (k >= 2) ? 0.75 : 0.25;

		expect[k] = texquadcol((int)(u0 + fx*uw),
		                       (int)(v0 + fy*vh));
		if(fbword((u64)qy[k]*fi->stride + (u64)qx[k]*4, &v) < 0){
			print("gpufs: quadtest tex: read %d,%d: %r\n",
			      qx[k], qy[k]);
			got[k] = 0;
			*ok = 0;
			continue;
		}
		got[k] = v;
	}
	print("gpufs: quadtest tex %d,%d %udx%ud -> TL %#ux TR %#ux BL %#ux BR %#ux %s\n",
	      x, y, w, w, got[0], got[1], got[2], got[3],
	      (got[0] & 0xffffff) == expect[0] &&
	      (got[1] & 0xffffff) == expect[1] &&
	      (got[2] & 0xffffff) == expect[2] &&
	      (got[3] & 0xffffff) == expect[3] ? "ok" : "WRONG");
	if((got[0] & 0xffffff) != expect[0] ||
	   (got[1] & 0xffffff) != expect[1] ||
	   (got[2] & 0xffffff) != expect[2] ||
	   (got[3] & 0xffffff) != expect[3])
		*ok = 0;
}

/*
 * The off-screen submit surface: a cached DMA chunk the GPU renders into
 * instead of the scanout.  It is the whole draw rect, so a 128x128 surface
 * holds the textured quad 1:1.
 */
static int
surfensure(Gpu *g, int w, int h)
{
	u64 len;

	if(g->surfbuf != nil && surfw == w && surfh == h)
		return 0;
	if(g->surfbuf != nil){
		drvdmafree(g->surfpa, g->surflen);
		g->surfbuf = nil;
	}
	len = (u64)w * h * 4;
	g->surfbuf = drvdma(&g->d, len, 4096, &g->surfpa);
	if(g->surfbuf == nil)
		return -1;
	g->surflen = len;
	surfw = w;
	surfh = h;
	return 0;
}

/*
 * Milestone D: render the textured quad into the off-screen surface and
 * read the four quadrant colours back from the CPU.  The render target is
 * the surface (base SurfVa, stride w*4) rather than FbVa; the four samples
 * are the same red/blue/green/white the scanout textured quad shows.
 */
static void
surftest(Gpu *g, int w, int h)
{
	u32 got[4], v;
	int qx[4], qy[4], k, ok;

	if(w < 16 || h < 16 || w > 1024 || h > 1024){
		print("gpufs: surf: %dx%d out of range\n", w, h);
		return;
	}
	if(surfensure(g, w, h) < 0){
		print("gpufs: surf: no surface: %r\n");
		return;
	}
	quadx = 0;
	quady = 0;
	quadw = w;
	quadh = h;
	quadu0 = quadv0 = 0;
	quadu1 = quadv1 = 1;
	quadblend = 0;
	/* The CPU zeroes the surface; that must reach DRAM before the GPU
	 * writes it (the same ownership rule as the varying chunks). */
	memset(g->surfbuf, 0, g->surflen);
	drvdmacache(DrvClean, g->surfpa, g->surflen);
	gpudraw(g, 11);
	/* The GPU wrote it: drop the CPU's lines before the readback. */
	drvdmacache(DrvInval, g->surfpa, g->surflen);
	print("gpufs: fbd dma inval surface=%#llux+%#llud\n",
	      g->surfpa, g->surflen);
	qx[0] = w/4;		qy[0] = h/4;
	qx[1] = 3*w/4;	qy[1] = h/4;
	qx[2] = w/4;		qy[2] = 3*h/4;
	qx[3] = 3*w/4;	qy[3] = 3*h/4;
	for(k = 0; k < 4; k++){
		memmove(&v, (u8 *)g->surfbuf + (u64)qy[k]*(w*4) +
		        (u64)qx[k]*4, 4);
		got[k] = v;
	}
	/* UV 0..1 over the 64x64 source: red, blue, green, white. */
	ok = (got[0] & 0xffffff) == 0x00ff0000 &&
	     (got[1] & 0xffffff) == 0x000000ff &&
	     (got[2] & 0xffffff) == 0x0000ff00 &&
	     (got[3] & 0xffffff) == 0x00ffffff;
	print("gpufs: quadtest surf %dx%d -> TL %#ux TR %#ux BL %#ux BR %#ux %s\n",
	      w, h, got[0], got[1], got[2], got[3], ok ? "ok" : "WRONG");
}

/*
 * Milestone E: the display handoff.  Render the textured quad into a
 * scanout-sized surface, read the quadrants back as a final GPU check,
 * then hand the surface to the VOP: /dev/display/ctl "fb <pa>" remaps the
 * VOP's IOMMU view (vop2present) and bumps the display sequence, which
 * /dev/display/events reports.  The GPU submit is synchronous, so both
 * jobs have completed and the JS end-of-job cache flush has put the pixels
 * in DRAM before the handoff; the display sequence before/after is the
 * fence that the VOP took the new buffer.
 */
static void
presenttest(Gpu *g)
{
	char buf[64];
	Fbinfo fi;
	int fd, n, before, after;

	if(fbinfo(&fi) < 0 || fi.width < 64 || fi.height < 64 ||
	   fi.stride != (int)(fi.width * 4)){
		print("gpufs: present: no usable scanout geometry\n");
		return;
	}
	if(surfensure(g, fi.width, fi.height) < 0){
		print("gpufs: present: no surface: %r\n");
		return;
	}
	quadx = 0;
	quady = 0;
	quadw = fi.width;
	quadh = fi.height;
	quadu0 = quadv0 = 0;
	quadu1 = quadv1 = 1;
	quadblend = 0;
	memset(g->surfbuf, 0, g->surflen);
	drvdmacache(DrvClean, g->surfpa, g->surflen);
	gpudraw(g, 11);
	/* The submits waited; make sure the GPU's pixels are in DRAM, then
	 * read them back through the CPU as the scanout test does. */
	drvdmacache(DrvClean, g->surfpa, g->surflen);
	{
		u32 got[4], v;
		int qx[4], qy[4], k, ok;

		qx[0] = fi.width/4;	qy[0] = fi.height/4;
		qx[1] = 3*fi.width/4;	qy[1] = fi.height/4;
		qx[2] = fi.width/4;	qy[2] = 3*fi.height/4;
		qx[3] = 3*fi.width/4;	qy[3] = 3*fi.height/4;
		drvdmacache(DrvInval, g->surfpa, g->surflen);
		for(k = 0; k < 4; k++){
			memmove(&v, (u8 *)g->surfbuf +
			        (u64)qy[k]*(fi.width*4) +
			        (u64)qx[k]*4, 4);
			got[k] = v;
		}
		ok = (got[0] & 0xffffff) == 0x00ff0000 &&
		     (got[1] & 0xffffff) == 0x000000ff &&
		     (got[2] & 0xffffff) == 0x0000ff00 &&
		     (got[3] & 0xffffff) == 0x00ffffff;
		print("gpufs: quadtest surf %dx%d -> TL %#ux TR %#ux BL %#ux BR %#ux %s\n",
		      fi.width, fi.height, got[0], got[1], got[2], got[3],
		      ok ? "ok" : "WRONG");
	}
	fd = open("/dev/display/events", OREAD);
	if(fd < 0){
		print("gpufs: present: no display events: %r\n");
		return;
	}
	n = read(fd, buf, sizeof buf - 1);
	close(fd);
	buf[n > 0 ? n : 0] = 0;
	before = n > 0 ? atoi(buf + 6) : -1;
	fd = open("/dev/display/ctl", OWRITE);
	if(fd < 0){
		print("gpufs: present: no display ctl: %r\n");
		return;
	}
	n = fprint(fd, "fb %#llux\n", g->surfpa);
	close(fd);
	if(n < 0){
		print("gpufs: present pa=%#llux sync=timeout WRONG: %r\n",
		      g->surfpa);
		return;
	}
	fd = open("/dev/display/events", OREAD);
	if(fd < 0){
		print("gpufs: present: no display events: %r\n");
		return;
	}
	n = read(fd, buf, sizeof buf - 1);
	close(fd);
	buf[n > 0 ? n : 0] = 0;
	after = n > 0 ? atoi(buf + 6) : -1;
	print("gpufs: present pa=%#llux frame=%d->%d sync=ok %s\n",
	      g->surfpa, before, after, after > before ? "ok" : "WRONG");
}

static void
quadtest(Gpu *g)
{
	/*
	 * The scanout is XRGB8888 (devvop's "vop 1 xrgb8888", vopfb.format 0):
	 * the word is 0xXXRRGGBB, so red is 0x00ff0000 and blue 0x000000ff.
	 * Asking for the RGBA-byte-order word would put blue on screen and the
	 * picture would be right while the label was wrong.
	 */
	static struct {
		u32	c;
		char	*name;
	} t[] = {
		{ 0x00ff0000, "red" },
		{ 0x0000ff00, "green" },
		{ 0x000000ff, "blue" },
		{ 0x00ffffff, "white" },
	};
	Fbinfo fi;
	int i, ok, x, y;
	u32 v, v0, v1, c, want;

	if(fbinfo(&fi) < 0){
		print("gpufs: quadtest: no scanout buffer\n");
		return;
	}
	print("gpufs: quadtest target %#llux pa %#llux stride %ud\n",
	      FbVa, fi.pa, fi.stride);
	print("gpufs: quadtest clear full screen\n");
	gpuclr(g, 0xff000000, 1920, 1080, 0, 0, 0, 0, 0);

	ok = 1;
	/*
	 * A blended quad before the opaque ones, over a blue destination:
	 * red at half alpha must read back as 0x80007f (within rounding).
	 * Both the per-draw clear and the scanout under the quad carry the
	 * destination, so the tile is blue whether the blend starts from the
	 * clear colour or loads the image (see the BLEND descriptor's Load
	 * Destination, v7.xml:591).
	 */
	x = 1800;
	y = 200;
	quadx = x - 32;
	quady = y - 32;
	quadw = quadh = 64;
	quadc0 = quadc1 = 0x80ff0000;	/* red, 50% alpha */
	quadblend = 1;
	quaddst = 0xff0000ff;		/* blue */
	want = blendover(quadc0, quaddst);
	print("gpufs: quadtest blend background %#ux\n", quaddst);
	gpuclr(g, quaddst, 1920, 1080, 0, 0, 0, 0, 0);
	gpudraw(g, 9);
	quadblend = 0;
	if(fbword((u64)y*fi.stride + (u64)x*4, &v) < 0 ||
	   fbword((u64)(y - 16)*fi.stride + (u64)(x - 16)*4, &v0) < 0 ||
	   fbword((u64)(y + 16)*fi.stride + (u64)(x + 16)*4, &v1) < 0){
		print("gpufs: quadtest blend: read %d,%d: %r\n", x, y);
		ok = 0;
	}else{
		print("gpufs: quadtest blend %#ux over %#ux at %d,%d -> %#ux %#ux %#ux expect %#ux %s\n",
		      quadc0, quaddst, x, y, v0, v, v1, want,
		      near(v0, want, 2) && near(v, want, 2) &&
		      near(v1, want, 2) ? "ok" : "WRONG");
		if(!(near(v0, want, 2) && near(v, want, 2) &&
		     near(v1, want, 2)))
			ok = 0;
	}
	/*
	 * Milestone B: the textured quad.  The quad geometry from mode 9
	 * with the blit's 64x64 four-quadrant source mapped across a
	 * 128x128 rect.  Its four quadrant centres must read what the blit
	 * has always shown: TL red, TR blue, BL green, BR white.
	 */
	textest(g, &fi, 900, 500, 128, 0, 0, 64, 64, &ok);
	/*
	 * Milestone C: an arbitrary source rectangle.  A 10x10 patch across
	 * the red/blue boundary (texels 27,11..37,21) drawn into the same
	 * size rect: the quarters must be red, blue, red, blue.  Ignoring
	 * the UVs (full 0..1) would give red, blue, green, white instead,
	 * and a wrong origin is red everywhere.
	 */
	textest(g, &fi, 300, 600, 128, 27, 11, 10, 10, &ok);
	quadu0 = quadv0 = 0;
	quadu1 = quadv1 = 1;
	/*
	 * The picture at the end is the four opaque quads on black, as the
	 * PNG check expects, so the blend's background does not survive.
	 */
	print("gpufs: quadtest clear black\n");
	gpuclr(g, 0xff000000, 1920, 1080, 0, 0, 0, 0, 0);
	for(i = 0; i < (int)nelem(t); i++){
		x = 200 + i*400;
		y = 200;
		quadx = x - 32;
		quady = y - 32;
		quadw = quadh = 64;
		quadc0 = quadc1 = t[i].c;
		gpudraw(g, 9);
		if(fbword((u64)y*fi.stride + (u64)x*4, &v) < 0 ||
		   fbword((u64)(y - 16)*fi.stride + (u64)(x - 16)*4, &v0) < 0 ||
		   fbword((u64)(y + 16)*fi.stride + (u64)(x + 16)*4, &v1) < 0){
			print("gpufs: quadtest %s: read %d,%d: %r\n",
			      t[i].name, x, y);
			ok = 0;
			continue;
		}
		/* X/alpha is not part of the colour; the scanout and the
		 * render target may not agree on it.  Sample both triangle
		 * halves as well as the centre: a shader covering only
		 * one of them used to leave the upper-left cyan. */
		c = t[i].c & 0xffffff;
		print("gpufs: quadtest %s %#ux at %d,%d -> %#ux %#ux %#ux %s\n",
		      t[i].name, t[i].c, x, y, v0, v, v1,
		      (v0 & 0xffffff) == c && (v & 0xffffff) == c &&
		      (v1 & 0xffffff) == c ? "ok" : "WRONG");
		if((v0 & 0xffffff) != c || (v & 0xffffff) != c ||
		   (v1 & 0xffffff) != c)
			ok = 0;
	}
	print("HARVEY-ARM64 GPU QUAD %s\n", ok ? "PASS" : "FAIL");
	/* the picture, after the verdict: one dump per run */
	fbdump();
}

/*
 * Submit a NULL job with an arbitrary leaf attribute word, so the permission
 * and cache encodings can be swept on hardware.
 */
static void
leaftest(Gpu *g, u32 bits)
{
	u32 raw;
	int k;

	if(mmuinit(g) < 0)
		return;
	softreset(g);
	if(gpupower(g) < 0 || mmuprogram(g) < 0)
		return;

	g->pt3[(JobVa >> 12) & 0x1ff] = (g->jobpa & ~0xfffULL) | (u64)bits;
	g->pt3[(DataVa >> 12) & 0x1ff] = (g->datapa & ~0xfffULL) | (u64)bits;
	drvdmacache(DrvClean, g->l3pa, 4096);
	if(mmucmd(g, AsCmdFlushMem) < 0 || mmucmd(g, AsCmdUpdate) < 0)
		print("gpufs: leaf mmu update failed\n");
	print("gpufs: leaf %#ux -> pte %#llux\n", bits,
	      g->pt3[(JobVa >> 12) & 0x1ff]);

	memset(g->job, 0, 4096);
	g->job[4] = 1 | (1 << 1) | (1 << 16);
	drvdmacache(DrvClean, g->jobpa, 4096);
	gpucacheflush(g);

	drw(&g->d, JobIntClear, 0x70007);
	drw(&g->d, JobIntMask, 0x70007);
	drw(&g->d, JSOFF(1, JsHeadLo), (u32)JobVa);
	drw(&g->d, JSOFF(1, JsHeadHi), (u32)((u64)JobVa >> 32));
	drw(&g->d, JSOFF(1, JsAffinityLo), 1);
	drw(&g->d, JSOFF(1, JsAffinityHi), 0);
	drw(&g->d, JSOFF(1, JsConfig), 0x87300);
	drw(&g->d, JSOFF(1, JsFlushId), drd(&g->d, GpuLatestFlush));
	drw(&g->d, JSOFF(1, JsCommand), 1);

	raw = 0;
	for(k = 0; k < 100; k++){
		raw = drd(&g->d, JobIntRawstat);
		if(raw & ((1 << 1) | (1 << 17)))
			break;
		sleep(1);
	}
	print("gpufs: leaf %#ux raw %#ux js %#ux asfault %#ux addr %#llux mmuint %#ux\n",
	      bits, raw, drd(&g->d, JSOFF(1, JsStatus)),
	      drd(&g->d, ASOFF(0, 0x1c)),
	      ((u64)drd(&g->d, ASOFF(0, 0x24)) << 32) | drd(&g->d, ASOFF(0, 0x20)),
	      drd(&g->d, MmuIntRawstat));
	drw(&g->d, JobIntClear, 0x70007);
}

/*
 * Same job, but the job and data leaves use AttrIndx 0 (the implementation
 * defined/non-cacheable attribute) instead of 1 (write-allocate).
 */
static void
nctest(Gpu *g)
{
	u32 raw;
	u64 va;
	int k;

	if(mmuinit(g) < 0)
		return;
	softreset(g);
	if(gpupower(g) < 0 || mmuprogram(g) < 0)
		return;

	for(va = JobVa; va <= DataVa; va += 4096){
		u64 pa = va == JobVa ? g->jobpa : g->datapa;
		g->pt3[(va >> 12) & 0x1ff] = (pa & ~0xfffULL) | 0x2c1ULL;
	}
	drvdmacache(DrvClean, g->l3pa, 4096);
	if(mmucmd(g, AsCmdFlushMem) < 0 || mmucmd(g, AsCmdUpdate) < 0)
		print("gpufs: nc mmu update failed\n");
	print("gpufs: nc l3 %#llux %#llux memattr %#ux\n",
	      g->pt3[(JobVa >> 12) & 0x1ff], g->pt3[(DataVa >> 12) & 0x1ff],
	      drd(&g->d, ASOFF(0, AsMemattrLo)));

	memset(g->job, 0, 4096);
	g->job[4] = 1 | (1 << 1) | (1 << 16);
	drvdmacache(DrvClean, g->jobpa, 4096);
	gpucacheflush(g);

	drw(&g->d, JobIntClear, 0x70007);
	drw(&g->d, JobIntMask, 0x70007);
	drw(&g->d, JSOFF(1, JsHeadLo), (u32)JobVa);
	drw(&g->d, JSOFF(1, JsHeadHi), (u32)((u64)JobVa >> 32));
	drw(&g->d, JSOFF(1, JsAffinityLo), 1);
	drw(&g->d, JSOFF(1, JsAffinityHi), 0);
	drw(&g->d, JSOFF(1, JsConfig), 0x87300);
	drw(&g->d, JSOFF(1, JsFlushId), drd(&g->d, GpuLatestFlush));
	drw(&g->d, JSOFF(1, JsCommand), 1);

	raw = 0;
	for(k = 0; k < 100; k++){
		raw = drd(&g->d, JobIntRawstat);
		if(raw & ((1 << 1) | (1 << 17)))
			break;
		sleep(1);
	}
	print("gpufs: nc raw %#ux js %#ux asfault %#ux asaddr %#llux mmuint %#ux\n",
	      raw, drd(&g->d, JSOFF(1, JsStatus)), drd(&g->d, ASOFF(0, 0x1c)),
	      ((u64)drd(&g->d, ASOFF(0, 0x24)) << 32) | drd(&g->d, ASOFF(0, 0x20)),
	      drd(&g->d, MmuIntRawstat));
	drw(&g->d, JobIntClear, 0x70007);
}

/*
 * Submit a NULL job whose page-table entry has been cleared.  A translation
 * fault proves the job manager fetches the header through our tables; another
 * DATA_INVALID_FAULT means it never translates the head address at all.
 */
static void
unmaptest(Gpu *g)
{
	u32 raw;
	int k;

	if(mmuinit(g) < 0)
		return;
	softreset(g);
	if(gpupower(g) < 0 || mmuprogram(g) < 0)
		return;

	/* Drop the leaf for JobVa, keep DataVa mapped. */
	g->pt3[(JobVa >> 12) & 0x1ff] = 0;
	drvdmacache(DrvClean, g->l3pa, 4096);
	if(mmucmd(g, AsCmdFlushMem) < 0)
		print("gpufs: unmap flush failed\n");
	print("gpufs: unmap l3 %#llux (cleared)\n",
	      g->pt3[(JobVa >> 12) & 0x1ff]);

	memset(g->job, 0, 4096);
	g->job[4] = 1 | (1 << 1) | (1 << 16);
	drvdmacache(DrvClean, g->jobpa, 4096);
	gpucacheflush(g);

	drw(&g->d, JobIntClear, 0x70007);
	drw(&g->d, JobIntMask, 0x70007);
	drw(&g->d, JSOFF(1, JsHeadLo), (u32)JobVa);
	drw(&g->d, JSOFF(1, JsHeadHi), (u32)((u64)JobVa >> 32));
	drw(&g->d, JSOFF(1, JsAffinityLo), 1);
	drw(&g->d, JSOFF(1, JsAffinityHi), 0);
	drw(&g->d, JSOFF(1, JsConfig), 0x87300);
	drw(&g->d, JSOFF(1, JsFlushId), drd(&g->d, GpuLatestFlush));
	drw(&g->d, JSOFF(1, JsCommand), 1);

	raw = 0;
	for(k = 0; k < 100; k++){
		raw = drd(&g->d, JobIntRawstat);
		if(raw & ((1 << 1) | (1 << 17)))
			break;
		sleep(1);
	}
	print("gpufs: unmap raw %#ux js %#ux mmuint %#ux mmustat %#ux asfault %#ux asaddr %#llux\n",
	      raw, drd(&g->d, JSOFF(1, JsStatus)), drd(&g->d, MmuIntRawstat),
	      drd(&g->d, 0x200c), drd(&g->d, ASOFF(0, 0x1c)),
	      ((u64)drd(&g->d, ASOFF(0, 0x24)) << 32) | drd(&g->d, ASOFF(0, 0x20)));
	drw(&g->d, JobIntClear, 0x70007);
}

/*
 * Full state dump around one NULL submission.  The GPU writes the exception
 * status back into the job header on a fault, so reading the header after the
 * fault says whether the JM ever reached it.
 */
static void
diagtest(Gpu *g, int slot, u32 type, u32 cfg, u32 hdr)
{
	u32 raw;
	int i, a, k;

	if(slot < 0 || slot > 2)
		slot = 1;
	if(mmuinit(g) < 0)
		return;

	/* Soft reset clears JS_STATUS, then power and MMU are reprogrammed. */
	softreset(g);
	if(gpupower(g) < 0 || mmuprogram(g) < 0)
		return;

	print("gpufs: diag jmcfg %#ux jsf %#ux/%#ux/%#ux flush %#ux status %#ux\n",
	      drd(&g->d, GpuJmConfig), drd(&g->d, 0xc0), drd(&g->d, 0xc4),
	      drd(&g->d, 0xc8), drd(&g->d, GpuLatestFlush),
	      drd(&g->d, GpuStatus));
	print("gpufs: diag jobpa %#llux datapa %#llux pgd %#llux l2 %#llux l3 %#llux\n",
	      g->jobpa, g->datapa, g->pgd[0], g->pt2[(JobVa >> 21) & 0x1ff],
	      g->pt3[(JobVa >> 12) & 0x1ff]);
	print("gpufs: diag as0 transtab %#ux/%#ux memattr %#ux/%#ux transcfg %#ux/%#ux status %#ux\n",
	      drd(&g->d, ASOFF(0, AsTranstabLo)), drd(&g->d, ASOFF(0, AsTranstabHi)),
	      drd(&g->d, ASOFF(0, AsMemattrLo)), drd(&g->d, ASOFF(0, AsMemattrHi)),
	      drd(&g->d, ASOFF(0, AsTranscfgLo)), drd(&g->d, ASOFF(0, AsTranscfgHi)),
	      drd(&g->d, ASOFF(0, AsStatus)));
	for(i = 0; i < 3; i++)
		print("gpufs: diag pre slot %d status %#ux cmdnext %#ux cfg %#ux cfgnext %#ux headnext %#ux/%#ux tail %#ux/%#ux\n",
		      i, drd(&g->d, JSOFF(i, JsStatus)), drd(&g->d, JSOFF(i, 0x60)),
		      drd(&g->d, JSOFF(i, 0x18)), drd(&g->d, JSOFF(i, 0x58)),
		      drd(&g->d, JSOFF(i, 0x40)), drd(&g->d, JSOFF(i, 0x44)),
		      drd(&g->d, JSOFF(i, 0x08)), drd(&g->d, JSOFF(i, 0x0c)));

	memset(g->job, 0, 4096);
	g->job[4] = hdr != 0 ? hdr : (1 | (type << 1) | (1 << 16));
	drvdmacache(DrvClean, g->jobpa, 4096);
	/* If the clean did not reach RAM, this invalidate drops the only copy
	 * of the header and the read below returns zeros. */
	drvdmacache(DrvInval, g->jobpa, 4096);
	print("gpufs: diag header after clean+inval %#ux %#ux %#ux %#ux %#ux %#ux %#ux %#ux\n",
	      g->job[0], g->job[1], g->job[2], g->job[3],
	      g->job[4], g->job[5], g->job[6], g->job[7]);
	gpucacheflush(g);
	print("gpufs: diag type %d sent %#ux %#ux %#ux %#ux %#ux %#ux %#ux %#ux\n",
	      (int)type, g->job[0], g->job[1], g->job[2], g->job[3],
	      g->job[4], g->job[5], g->job[6], g->job[7]);

	drw(&g->d, JobIntClear, 0x70007);
	drw(&g->d, JobIntMask, 0x70007);
	drw(&g->d, JSOFF(slot, JsHeadLo), (u32)JobVa);
	drw(&g->d, JSOFF(slot, JsHeadHi), (u32)((u64)JobVa >> 32));
	drw(&g->d, JSOFF(slot, JsAffinityLo), 1);
	drw(&g->d, JSOFF(slot, JsAffinityHi), 0);
	drw(&g->d, JSOFF(slot, JsConfig), cfg);
	drw(&g->d, JSOFF(slot, JsFlushId), drd(&g->d, GpuLatestFlush));
	drw(&g->d, JSOFF(slot, JsCommand), 1);

	raw = 0;
	for(k = 0; k < 200; k++){
		raw = drd(&g->d, JobIntRawstat);
		if(raw & ((1 << slot) | (1 << (slot + 16))))
			break;
		sleep(1);
	}
	print("gpufs: diag cfg %#ux slot %d raw %#ux status %#ux cmdnext %#ux cmd %#ux cfg %#ux cfgnext %#ux\n",
	      cfg, slot, raw, drd(&g->d, JSOFF(slot, JsStatus)),
	      drd(&g->d, JSOFF(slot, 0x60)), drd(&g->d, JSOFF(slot, 0x20)),
	      drd(&g->d, JSOFF(slot, 0x18)), drd(&g->d, JSOFF(slot, 0x58)));
	print("gpufs: diag slot %d head %#ux/%#ux tail %#ux/%#ux headnext %#ux/%#ux\n",
	      slot, drd(&g->d, JSOFF(slot, 0x00)), drd(&g->d, JSOFF(slot, 0x04)),
	      drd(&g->d, JSOFF(slot, 0x08)), drd(&g->d, JSOFF(slot, 0x0c)),
	      drd(&g->d, JSOFF(slot, 0x40)), drd(&g->d, JSOFF(slot, 0x44)));
	print("gpufs: diag got %#ux %#ux %#ux %#ux %#ux %#ux %#ux %#ux\n",
	      g->job[0], g->job[1], g->job[2], g->job[3],
	      g->job[4], g->job[5], g->job[6], g->job[7]);
	print("gpufs: diag gpuint %#ux stat %#ux fault %#ux addr %#llux mmuint %#ux stat %#ux\n",
	      drd(&g->d, GpuIntRawstat), drd(&g->d, GpuIntStat),
	      drd(&g->d, GpuFaultStatus),
	      ((u64)drd(&g->d, GpuFaultAddrHi) << 32) | drd(&g->d, GpuFaultAddrLo),
	      drd(&g->d, MmuIntRawstat), drd(&g->d, 0x200c));
	for(a = 0; a < 8; a++)
		print("gpufs: diag as %d fault %#ux status %#ux addr %#llux\n", a,
		      drd(&g->d, ASOFF(a, 0x1c)), drd(&g->d, ASOFF(a, AsStatus)),
		      ((u64)drd(&g->d, ASOFF(a, 0x24)) << 32) | drd(&g->d, ASOFF(a, 0x20)));
	drw(&g->d, JobIntClear, (1 << slot) | (1 << (slot + 16)));
}

/* Two NULL jobs linked by Next: the minimal chain Linux would submit. */
static void
chaintest(Gpu *g, u32 cfg)
{
	u32 *j2, raw;
	int i, done, err;

	if(mmuinit(g) < 0 || mmuprogram_a64(g) < 0)
		return;

	memset(g->job, 0, 4096);
	g->job[4] = 1 | (1 << 1) | (1 << 16);	/* NULL, index 1 */
	g->job[6] = JobVa + 0x40;		/* Next */
	g->job[7] = 0;
	j2 = (u32 *)((u8 *)g->job + 0x40);
	j2[4] = 1 | (1 << 1) | (2 << 16);	/* NULL, index 2 */
	j2[6] = 0;
	j2[7] = 0;
	drvdmacache(DrvClean, g->jobpa, 4096);
	gpucacheflush(g);

	drw(&g->d, JobIntClear, 0x70007);
	drw(&g->d, JobIntMask, 0x70007);
	drw(&g->d, JSOFF(1, JsFlushId), drd(&g->d, GpuLatestFlush));
	drw(&g->d, JSOFF(1, JsHeadLo), (u32)JobVa);
	drw(&g->d, JSOFF(1, JsHeadHi), (u32)((u64)JobVa >> 32));
	drw(&g->d, JSOFF(1, JsAffinityLo), 1);
	drw(&g->d, JSOFF(1, JsAffinityHi), 0);
	drw(&g->d, JSOFF(1, JsConfig), cfg | (1 << 14));
	drw(&g->d, JSOFF(1, JsCommand), 1);

	done = err = 0;
	for(i = 0; i < 1000; i++){
		raw = drd(&g->d, JobIntRawstat);
		if(raw & (1 << 1)){ done = 1; break; }
		if(raw & (1 << 17)){ err = 1; break; }
		sleep(1);
	}
	drw(&g->d, JobIntClear, 0x20002);
	print("gpufs: chain cfg %#ux %s raw %#ux js %#ux as %#ux addr %#llux\n",
	      cfg, done ? "PASS" : (err ? "FAIL" : "TIMEOUT"), raw,
	      drd(&g->d, JSOFF(1, JsStatus)),
	      drd(&g->d, ASOFF(0, 0x1c)),
	      ((u64)drd(&g->d, ASOFF(0, 0x24)) << 32) | drd(&g->d, ASOFF(0, 0x20)));
}

/* A NULL job on one slot: no payload, no shader, just the queue. */
static void
nulltest(Gpu *g, int slot)
{
	u32 raw;
	int i, done, err;

	if(slot < 0 || slot > 2)
		return;
	if(mmuinit(g) < 0 || mmuprogram(g) < 0)
		return;

	done = err = 0;
	memset(g->job, 0, 4096);
	g->job[4] = 1 | (1 << 1) | (1 << 16);	/* NULL, index 1 */
	drvdmacache(DrvClean, g->jobpa, 4096);
	gpucacheflush(g);

	drw(&g->d, JobIntClear, 0xffffffff);
	drw(&g->d, JobIntMask, 0);
	drw(&g->d, JSOFF(slot, JsHeadLo), (u32)JobVa);
	drw(&g->d, JSOFF(slot, JsHeadHi), (u32)((u64)JobVa >> 32));
	drw(&g->d, JSOFF(slot, JsAffinityLo), 1);
	drw(&g->d, JSOFF(slot, JsAffinityHi), 0);
	drw(&g->d, JSOFF(slot, JsConfig), 0x87b00);
	drw(&g->d, JSOFF(slot, JsCommand), 1);

	for(i = 0; i < 1000; i++){
		raw = drd(&g->d, JobIntRawstat);
		if(raw & (1 << slot)){
			done = 1;
			break;
		}
		if(raw & (1 << (slot + 16))){
			err = 1;
			break;
		}
		sleep(1);
	}
	drw(&g->d, JobIntClear, (1 << slot) | (1 << (slot + 16)));
	print("gpufs: null slot %d %s raw %#ux js %#ux head %#ux tail %#ux\n",
	      slot, done ? "PASS" : (err ? "FAIL" : "TIMEOUT"), raw,
	      drd(&g->d, JSOFF(slot, JsStatus)),
	      drd(&g->d, JSOFF(slot, 0x00)), drd(&g->d, JSOFF(slot, 0x08)));
}

/*
 * The first job: a WRITE_VALUE header at JobVa, writing 0xcafebabedeadbeef
 * to DataVa.  No shader, no tiler; this proves the page tables, the job
 * manager and the completion path before any compiler work.
 */
static void
jobtest(Gpu *g)
{
	u32 raw, cfg;
	int i, done, err;

	done = err = 0;
	g->jobok = 0;
	g->jobval = 0;
	print("gpufs: test mmuinit\n");
	if(mmuinit(g) < 0)
		return;
	print("gpufs: test mmuprogram\n");
	if(mmuprogram(g) < 0)
		return;
	print("gpufs: test submit slot %d\n", JobSlot);

	/* Header: Is64b, Type=WRITE_VALUE.  Payload at word 8. */
	g->job[4] = 1 | (JobTypeWriteValue << 1) | (1 << 16);
	g->job[8] = DataVa;
	g->job[9] = (u64)DataVa >> 32;
	g->job[10] = WriteValueImmediate64;
	g->job[12] = 0xdeadbeef;
	g->job[13] = 0xcafebabe;
	*(u64 *)g->data = 0;
	drvdmacache(DrvClean, g->jobpa, 4096);
	drvdmacache(DrvClean, g->datapa, 4096);

	drw(&g->d, JobIntClear, 0xffffffff);
	drw(&g->d, JobIntMask, 0);
	drw(&g->d, JSOFF(JobSlot, JsHeadLo), (u32)JobVa);
	drw(&g->d, JSOFF(JobSlot, JsHeadHi), (u32)((u64)JobVa >> 32));
	drw(&g->d, JSOFF(JobSlot, JsAffinityLo), 1);
	drw(&g->d, JSOFF(JobSlot, JsAffinityHi), 0);
	cfg = (8 << 16) | (3 << 8) | (3 << 12) | (1 << 14) | (1 << 11);
	drw(&g->d, JSOFF(JobSlot, JsConfig), cfg);
	drw(&g->d, JSOFF(JobSlot, JsCommand), 1);
	print("gpufs: test poll\n");

	for(i = 0; i < 1000; i++){
		raw = drd(&g->d, JobIntRawstat);
		if(raw & (1 << JobSlot)){
			done = 1;
			break;
		}
		if(raw & (1 << (JobSlot + 16))){
			err = 1;
			break;
		}
		sleep(1);
	}
	drw(&g->d, JobIntClear, (1 << JobSlot) | (1 << (JobSlot + 16)));

	if(!done && !err){
		snprint(g->joberr, sizeof g->joberr,
		        "job timeout raw %#ux js %#ux mmu %#ux as %#ux",
		        raw, drd(&g->d, JSOFF(JobSlot, JsStatus)),
		        drd(&g->d, MmuIntRawstat),
		        drd(&g->d, ASOFF(0, AsStatus)));
		setwhy(g, "%s", g->joberr);
		gpudump(g);
		return;
	}
	if(err){
		snprint(g->joberr, sizeof g->joberr,
		        "job error raw %#ux js %#ux head %#ux tail %#ux mmu %#ux as %#ux",
		        raw, drd(&g->d, JSOFF(JobSlot, JsStatus)),
		        drd(&g->d, JSOFF(JobSlot, 0x00)), drd(&g->d, JSOFF(JobSlot, 0x08)),
		        drd(&g->d, MmuIntRawstat),
		        drd(&g->d, ASOFF(0, AsStatus)));
		setwhy(g, "%s", g->joberr);
		gpudump(g);
		return;
	}

	drvdmacache(DrvInval, g->datapa, 4096);
	g->jobval = *(u64 *)g->data;
	g->jobok = g->jobval == 0xcafebabedeadbeefULL;
	if(!g->jobok){
		snprint(g->joberr, sizeof g->joberr,
		        "job wrote %#llux", g->jobval);
		setwhy(g, "%s", g->joberr);
	}
}

static void
fsread(Req *r, void *aux)
{
	Gpu *g;
	char buf[1024];
	char *name;

	g = aux;
	name = drvfile(r)->name;
	if(strcmp(name, "status") == 0){
		qlock(&g->lk);
		statustext(g, buf, sizeof buf);
		qunlock(&g->lk);
		readstr(r, buf);
		respond(r, nil);
		return;
	}
	if(strcmp(name, "regs") == 0){
		qlock(&g->lk);
		regstext(g, buf, sizeof buf);
		qunlock(&g->lk);
		readstr(r, buf);
		respond(r, nil);
		return;
	}
	respond(r, "read not permitted");
}

static void
fswrite(Req *r, void *aux)
{
	Gpu *g;
	/* "quad <x> <y> <w> <h> <c> [c] [blend [dst]]" needs more than 32. */
	char cmd[128];
	int n;

	g = aux;
	n = r->ifcall.count;
	if(n > (int)sizeof cmd - 1)
		n = sizeof cmd - 1;
	memmove(cmd, r->ifcall.data, n);
	cmd[n] = 0;
	while(n > 0 && (cmd[n-1] == '\n' || cmd[n-1] == '\r' ||
	        cmd[n-1] == ' ' || cmd[n-1] == '\t'))
		cmd[--n] = 0;

	qlock(&g->lk);
	if(strcmp(cmd, "fbdump") == 0){
		fbdump();
		r->ofcall.count = r->ifcall.count;
		respond(r, nil);
		qunlock(&g->lk);
		return;
	}
	if(strcmp(cmd, "dmatest") == 0){
		/*
		 * The draw path maps the same six VA ranges on every draw:
		 * descriptor pool, tiler heap, scanout, blit source and the
		 * two varying buffers.  Each map used to take a drvkit chunk
		 * slot for its level-3 tables, so a second quadtest in one
		 * process ran out at Maxchunk (64).  Run the sequence 24
		 * times -- more than two quadtests' worth of draws -- and it
		 * must keep mapping.  Needs no GPU: mapgpu only allocates
		 * chunks and writes the page tables.
		 */
		void *p;
		u64 pa;
		int k, ok;

		ok = 1;
		if(mmuinit(g) < 0){
			print("gpufs: dmatest FAIL: %s\n", g->why);
			ok = 0;
		}
		p = ok ? dmazero(g, &pa) : nil;
		if(ok && p == nil){
			print("gpufs: dmatest FAIL: no test page: %r\n");
			ok = 0;
		}
		for(k = 0; ok && k < 24; k++){
			if(mapgpu(g, 0xa000000, pa, 0x1a000) < 0 ||
			   mapgpu(g, HeapVa, pa, Heapsize) < 0 ||
			   mapgpu(g, FbVa, pa, 0x7e9000) < 0 ||
			   mapgpu(g, SrcVa, pa, 0x4000) < 0 ||
			   mapgpu(g, VarVa, pa, 4096) < 0 ||
			   mapgpu(g, PosVa, pa, 4096) < 0){
				print("gpufs: dmatest FAIL at draw %d: %r\n", k);
				ok = 0;
			}
		}
		print("gpufs: dmatest %s after %d draws\n", ok ? "PASS" : "FAIL", k);
		r->ofcall.count = r->ifcall.count;
		respond(r, nil);
		qunlock(&g->lk);
		return;
	}
	if(strcmp(cmd, "power on") == 0){
		if(g->powered || pmuon(g) == 0){
			ident(g);
			r->ofcall.count = r->ifcall.count;
			respond(r, nil);
		}else
			respond(r, g->why);
		qunlock(&g->lk);
		return;
	}
	if(strcmp(cmd, "power off") == 0){
		pmuoff(g);
		r->ofcall.count = r->ifcall.count;
		respond(r, nil);
		qunlock(&g->lk);
		return;
	}
	if(strcmp(cmd, "reset") == 0){
		if(g->powered){
			softreset(g);
			irqmask(g);
			ident(g);
			r->ofcall.count = r->ifcall.count;
			respond(r, nil);
		}else
			respond(r, "power is off");
		qunlock(&g->lk);
		return;
	}
	if(strcmp(cmd, "probe") == 0){
		if(g->powered)
			ident(g);
		r->ofcall.count = r->ifcall.count;
		respond(r, nil);
		qunlock(&g->lk);
		return;
	}
	if(strcmp(cmd, "matrix") == 0){
		print("gpufs: ctl matrix\n");
		if(g->powered || pmuon(g) == 0){
			if(gpupower(g) == 0)
				identitymatrix(g);
			r->ofcall.count = r->ifcall.count;
			respond(r, nil);
		}else
			respond(r, g->why);
		qunlock(&g->lk);
		return;
	}
	if(strcmp(cmd, "dump") == 0){
		print("gpufs: ctl dump\n");
		dumpregs(g);
		r->ofcall.count = r->ifcall.count;
		respond(r, nil);
		qunlock(&g->lk);
		return;
	}
	if(strncmp(cmd, "peek", 4) == 0){
		print("gpufs: ctl peek\n");
		fbpeek(cmd[4] == ' ' ? strtoull(cmd + 5, nil, 0) : 0);
		r->ofcall.count = r->ifcall.count;
		respond(r, nil);
		qunlock(&g->lk);
		return;
	}
	if(strncmp(cmd, "pool", 4) == 0){
		/* Dump words of the draw pool, for checking what the driver
		 * actually put in GPU memory. */
		u32 off;
		int i, n;
		if(g->drawbuf == nil){
			print("gpufs: pool: no pool\n");
		}else{
			off = cmd[4] == ' ' ? strtoul(cmd + 5, nil, 0) : 0;
			n = 4;
			for(i = 0; i < n; i++)
				print("pool %#ux: %#ux %#ux %#ux %#ux\n",
				      off + i * 16,
				      ((u32 *)(g->drawbuf + off))[i * 4 + 0],
				      ((u32 *)(g->drawbuf + off))[i * 4 + 1],
				      ((u32 *)(g->drawbuf + off))[i * 4 + 2],
				      ((u32 *)(g->drawbuf + off))[i * 4 + 3]);
		}
		r->ofcall.count = r->ifcall.count;
		respond(r, nil);
		qunlock(&g->lk);
		return;
	}
	if(strcmp(cmd, "pwr") == 0){
		print("gpufs: ctl pwr\n");
		if(g->powered || pmuon(g) == 0){
			pwrtest(g);
			r->ofcall.count = r->ifcall.count;
			respond(r, nil);
		}else
			respond(r, g->why);
		qunlock(&g->lk);
		return;
	}
	if(strncmp(cmd, "leaf", 4) == 0){
		u32 bits = 0x2c5;

		if(cmd[4] == ' ')
			bits = strtoul(cmd + 5, nil, 0);
		print("gpufs: ctl leaf %#ux\n", bits);
		if(g->powered || pmuon(g) == 0){
			leaftest(g, bits);
			r->ofcall.count = r->ifcall.count;
			respond(r, nil);
		}else
			respond(r, g->why);
		qunlock(&g->lk);
		return;
	}
	if(strcmp(cmd, "nc") == 0){
		print("gpufs: ctl nc\n");
		if(g->powered || pmuon(g) == 0){
			nctest(g);
			r->ofcall.count = r->ifcall.count;
			respond(r, nil);
		}else
			respond(r, g->why);
		qunlock(&g->lk);
		return;
	}
	if(strcmp(cmd, "unmap") == 0){
		print("gpufs: ctl unmap\n");
		if(g->powered || pmuon(g) == 0){
			unmaptest(g);
			r->ofcall.count = r->ifcall.count;
			respond(r, nil);
		}else
			respond(r, g->why);
		qunlock(&g->lk);
		return;
	}
	if(strncmp(cmd, "clear", 5) == 0){
		u32 color = 0xff0000ff, cw = 0, ch = 0, tiled = 0, cfgarg = 0, local = 0;
		char *q;

		if(cmd[5] == ' '){
			color = strtoul(cmd + 6, &q, 0);
			cw = strtoul(q, &q, 0);
			ch = strtoul(q, &q, 0);
			tiled = strtoul(q, &q, 0);
			cfgarg = strtoul(q, &q, 0);
			local = strtoul(q, &q, 0);
		}
		print("gpufs: ctl clear %#ux %ud %ud tiled %ud cfg %#ux local %ud\n",
		      color, cw, ch, tiled, cfgarg, local);
		if(g->powered || pmuon(g) == 0){
			gpuclr(g, color, cw, ch, tiled, cfgarg, local, 0, 0);
			r->ofcall.count = r->ifcall.count;
			respond(r, nil);
		}else
			respond(r, g->why);
		qunlock(&g->lk);
		return;
	}
	if(strncmp(cmd, "fill", 4) == 0){
		u32 color = 0xff00ff00;
		int fx = 0, fy = 0;
		u32 fw = 0, fh = 0;
		char *q;

		if(cmd[4] == ' '){
			fx = strtoul(cmd + 5, &q, 0);
			fy = strtoul(q, &q, 0);
			fw = strtoul(q, &q, 0);
			fh = strtoul(q, &q, 0);
			color = strtoul(q, &q, 0);
		}
		print("gpufs: ctl fill %d,%d %ud x %ud %#ux\n", fx, fy, fw, fh, color);
		if(g->powered || pmuon(g) == 0){
			gpuclr(g, color, fw, fh, 0, 0, 0, fx, fy);
			r->ofcall.count = r->ifcall.count;
			respond(r, nil);
		}else
			respond(r, g->why);
		qunlock(&g->lk);
		return;
	}
	if(strncmp(cmd, "blit", 4) == 0){
		u64 srcpa = 0;
		u32 w = 1920, h = 1080;
		char *q;

		if(cmd[4] == ' '){
			srcpa = strtoull(cmd + 5, &q, 0);
			w = strtoul(q, &q, 0);
			h = strtoul(q, &q, 0);
		}
		print("gpufs: ctl blit src %#llux %ud x %ud\n", srcpa, w, h);
		if(g->powered || pmuon(g) == 0){
			if(srcpa == 0 && blittest(g, &srcpa, &w, &h) < 0){
				respond(r, "no blit source");
				qunlock(&g->lk);
				return;
			}
			g->blitsrcpa = srcpa;
			g->blitw = w;
			g->blith = h;
			gpudraw(g, 8);
			g->blitsrcpa = 0;
			g->blitw = g->blith = 0;
			r->ofcall.count = r->ifcall.count;
			respond(r, nil);
		}else
			respond(r, g->why);
		qunlock(&g->lk);
		return;
	}
	if(strcmp(cmd, "quadtest") == 0){
		/*
		 * Exact, and ahead of the "quad" handler: that one matched a
		 * prefix, so it swallowed "quadtest" and the self-check never
		 * ran.  It needs no GPU until it has a scanout buffer, so -f
		 * can exercise the dispatch.
		 */
		print("gpufs: ctl quadtest\n");
		if(fbonly || g->powered || pmuon(g) == 0){
			quadtest(g);
			r->ofcall.count = r->ifcall.count;
			respond(r, nil);
		}else
			respond(r, g->why);
		qunlock(&g->lk);
		return;
	}
	/* "present": render the textured quad into a scanout-sized surface
	 * and hand that surface to the display. */
	if(strcmp(cmd, "present") == 0){
		print("gpufs: ctl present\n");
		if(g->powered || pmuon(g) == 0){
			presenttest(g);
			r->ofcall.count = r->ifcall.count;
			respond(r, nil);
		}else
			respond(r, g->why);
		qunlock(&g->lk);
		return;
	}
	/* "surface" alone, or "surface <w> <h>": render the textured quad
	 * into an off-screen DMA surface and read the four quadrants back. */
	if(strcmp(cmd, "surface") == 0 || strncmp(cmd, "surface ", 8) == 0){
		char *q;
		int w = 128, h = 128;

		if(cmd[7] == ' '){
			w = strtoul(cmd + 8, &q, 0);
			h = strtoul(q, &q, 0);
		}
		print("gpufs: ctl surface %dx%d\n", w, h);
		if(g->powered || pmuon(g) == 0){
			surftest(g, w, h);
			r->ofcall.count = r->ifcall.count;
			respond(r, nil);
		}else
			respond(r, g->why);
		qunlock(&g->lk);
		return;
	}
	/* "quadtex" alone, or "quadtex <x> <y> <w> <h> [<u0> <v0> <u1> <v1>]":
	 * the textured quad from mode 10.  The optional four numbers are the
	 * source rectangle in texels of the 64x64 texture the blit samples;
	 * without them the whole texture is used. */
	if(strcmp(cmd, "quadtex") == 0 || strncmp(cmd, "quadtex ", 8) == 0){
		char *q, *t;
		u32 u0 = 0, v0 = 0, u1 = 64, v1 = 64;

		quadx = 900;
		quady = 500;
		quadw = quadh = 128;
		if(cmd[7] == ' '){
			quadx = strtoul(cmd + 8, &q, 0);
			quady = strtoul(q, &q, 0);
			quadw = strtoul(q, &q, 0);
			quadh = strtoul(q, &q, 0);
			for(t = q; *t == ' '; t++)
				;
			if(*t != 0){
				u0 = strtoul(t, &t, 0);
				v0 = strtoul(t, &t, 0);
				u1 = strtoul(t, &t, 0);
				v1 = strtoul(t, &t, 0);
			}
		}
		quadu0 = u0 / 64.0;
		quadv0 = v0 / 64.0;
		quadu1 = u1 / 64.0;
		quadv1 = v1 / 64.0;
		print("gpufs: ctl quadtex %d,%d %ud x %ud src %ud,%ud %udx%ud\n",
		      quadx, quady, quadw, quadh, u0, v0, u1 - u0, v1 - v0);
		if(g->powered || pmuon(g) == 0){
			gpudraw(g, 10);
			r->ofcall.count = r->ifcall.count;
			respond(r, nil);
		}else
			respond(r, g->why);
		qunlock(&g->lk);
		return;
	}
	/* "quad" alone, or "quad <x> <y> <w> <h> <c> [c] [blend [dst]]": not a
	 * prefix, so a later command cannot be hidden behind it. */
	if(strcmp(cmd, "quad") == 0 || strncmp(cmd, "quad ", 5) == 0){
		char *q, *t;

		quadx = quady = 0;
		quadw = quadh = 64;
		quadc0 = quadc1 = 0xff0000ff;
		quadblend = 0;
		quaddst = 0;
		if(cmd[4] == ' '){
			quadx = strtoul(cmd + 5, &q, 0);
			quady = strtoul(q, &q, 0);
			quadw = strtoul(q, &q, 0);
			quadh = strtoul(q, &q, 0);
			quadc0 = strtoul(q, &q, 0);
			quadc1 = quadc0;
			for(t = q; *t == ' '; t++)
				;
			if(strncmp(t, "blend", 5) == 0 &&
			   (t[5] == 0 || t[5] == ' ')){
				quadblend = 1;
				for(t += 5; *t == ' '; t++)
					;
				if(*t != 0)
					quaddst = strtoul(t, &q, 0);
			}else if(*q != 0)
				quadc1 = strtoul(q, &q, 0);
		}
		print("gpufs: ctl quad %d,%d %ud x %ud %#ux -> %#ux",
		      quadx, quady, quadw, quadh, quadc0, quadc1);
		if(quadblend)
			print(" blend over %#ux", quaddst);
		print("\n");
		if(g->powered || pmuon(g) == 0){
			gpudraw(g, 9);
			r->ofcall.count = r->ifcall.count;
			respond(r, nil);
		}else
			respond(r, g->why);
		qunlock(&g->lk);
		return;
	}
	if(strncmp(cmd, "draw", 4) == 0){
		int mode = cmd[4] == ' ' ? atoi(cmd + 5) : 0;
		print("gpufs: ctl draw %d\n", mode);
		if(g->powered || pmuon(g) == 0){
			gpudraw(g, mode);
			r->ofcall.count = r->ifcall.count;
			respond(r, nil);
		}else
			respond(r, g->why);
		qunlock(&g->lk);
		return;
	}
	if(strncmp(cmd, "diag", 4) == 0){
		int slot;
		u32 type, cfg, hdr;
		char *p;

		slot = 1;
		type = 1;
		cfg = 0x87300;
		hdr = 0;
		p = cmd;
		while(*p != 0 && *p != ' ')
			p++;			/* end of "diag" */
		if(*p != 0){
			slot = atoi(p + 1);
			p++;			/* first digit of slot */
			while(*p >= '0' && *p <= '9')
				p++;
			if(*p == ' '){
				type = atoi(p + 1);
				p++;
				while(*p != 0 && *p != ' ')
					p++;
				if(*p == ' '){
					cfg = strtoul(p + 1, nil, 0);
					p++;
					while(*p != 0 && *p != ' ')
						p++;
					if(*p == ' ')
						hdr = strtoul(p + 1, nil, 0);
				}
			}
		}
		print("gpufs: ctl cmd <%s> slot %d type %d cfg %#ux hdr %#ux\n",
		      cmd, slot, (int)type, cfg, hdr);
		if(g->powered || pmuon(g) == 0){
			diagtest(g, slot, type, cfg, hdr);
			r->ofcall.count = r->ifcall.count;
			respond(r, nil);
		}else
			respond(r, g->why);
		qunlock(&g->lk);
		return;
	}
	if(strcmp(cmd, "chain") == 0){
		print("gpufs: ctl chain\n");
		if(g->powered || pmuon(g) == 0){
			if(gpupower(g) == 0){
				chaintest(g, 0x87300);
				chaintest(g, 0x87b00);
			}
			r->ofcall.count = r->ifcall.count;
			respond(r, nil);
		}else
			respond(r, g->why);
		qunlock(&g->lk);
		return;
	}
	if(strcmp(cmd, "identity") == 0){
		print("gpufs: ctl identity\n");
		if(g->powered || pmuon(g) == 0){
			if(gpupower(g) == 0)
				identitytest(g);
			r->ofcall.count = r->ifcall.count;
			respond(r, nil);
		}else
			respond(r, g->why);
		qunlock(&g->lk);
		return;
	}
	if(strncmp(cmd, "null", 4) == 0){
		int slot;

		slot = cmd[4] == ' ' ? atoi(cmd + 5) : 1;
		print("gpufs: ctl null slot %d\n", slot);
		if(g->powered || pmuon(g) == 0){
			if(gpupower(g) == 0)
				nulltest(g, slot);
			r->ofcall.count = r->ifcall.count;
			respond(r, nil);
		}else
			respond(r, g->why);
		qunlock(&g->lk);
		return;
	}
	if(strcmp(cmd, "test") == 0){
		print("gpufs: ctl test power\n");
		if(g->powered || pmuon(g) == 0){
			if(gpupower(g) == 0){
				print("gpufs: ctl test job\n");
				jobtest(g);
			}
			r->ofcall.count = r->ifcall.count;
			respond(r, nil);
		}else
			respond(r, g->why);
		qunlock(&g->lk);
		return;
	}
	qunlock(&g->lk);
	respond(r, "unknown command");
}

static DrvFile files[] = {
	{ "status",	0444,	&gpu,	fsread,	nil },
	{ "regs",	0444,	&gpu,	fsread,	nil },
	{ "ctl",	0666,	&gpu,	nil,	fswrite },
};

/*
 * This program is the Mali Bifrost implementation of the GPU service; any
 * other GPU in #P is handed to the driver that owns it.  Class "gpu" is
 * shared with unrelated blocks (the phone classifies its cameras there),
 * so the model is matched on the compatible string, never on scan order.
 */
static struct {
	char	*compat;	/* substring of the node's compatible */
	char	*path;
} backends[] = {
	{ "qcom,adreno",	"/boot/adrenofs" },
	{ "qcom,kgsl",		"/boot/adrenofs" },
};

static char *malicompat[] = {
	"arm,mali-bifrost",
	"rockchip,rk3568-mali",
	"rockchip,rk3568-gpu",
};

static void
usage(void)
{
	fprint(2, "usage: gpufs [-f|-i|-t]\n");
	exits("usage");
}

void
main(int argc, char **argv)
{
	DrvSrv *s;
	int info, test;

	info = 0;
	test = 0;
	ARGBEGIN{
	case 'f':
		fbonly = 1;
		break;
	case 'i':
		info = 1;
		break;
	case 't':
		test = 1;
		break;
	default:
		usage();
	}ARGEND
	if(argc != 0)
		usage();

	if(fbonly){
		/*
		 * fbdump reads only the scanout: the service runs with no GPU
		 * claimed, which lets a board with no driver photograph the
		 * screen and lets QEMU test the dump itself.
		 */
		s = drvsrv("gpu", files, nelem(files));
		if(s == nil)
			drvfail("gpufs: cannot build 9P tree");
		drvsrvpost(s);
		drvhealthrun("gpufs");
	}

	/*
	 * Find *our* GPU, not just any gpu-class node, and hand anything
	 * else over before it is claimed or mapped.
	 */
	{
		int i, mine = 0;

		for(i = 0; i < (int)nelem(malicompat); i++)
			if(drvfindcompat(&gpu.d, "gpu", malicompat[i]) == 0){
				mine = 1;
				break;
			}
		if(!mine){
			for(i = 0; i < (int)nelem(backends); i++){
				Drv d;

				if(drvfindcompat(&d, "gpu", backends[i].compat) < 0)
					continue;
				if(info)
					print("gpufs: %s is not Mali, running %s\n",
					      d.name, backends[i].path);
				exec(backends[i].path, argv);
				fprint(2, "gpufs: exec %s: %r\n",
				       backends[i].path);
				exits("exec");
			}
			if(info)
				print("gpufs: no driver for the gpu in #P\n");
			exits("noudev");
		}
	}
	if(drvmap(&gpu.d) < 0){
		setwhy(&gpu, "cannot map %s: %r", gpu.d.name);
	}else{
		gpu.mapped = 1;
		if(pmuon(&gpu) == 0){
			softreset(&gpu);
			irqmask(&gpu);
			ident(&gpu);
			if(test){
				print("gpufs: test power\n");
				if(gpupower(&gpu) == 0){
					print("gpufs: test mmu/job\n");
					jobtest(&gpu);
				}
			}
		}
	}

	if(info || test){
		char buf[1024];

		statustext(&gpu, buf, sizeof buf);
		print("%s", buf);
		if(test){
			if(gpu.jobok)
				print("HARVEY-ARM64 GPU JOB PASS value 0x%llux\n",
				      gpu.jobval);
			else
				print("HARVEY-ARM64 GPU JOB FAIL %s\n",
				      gpu.joberr[0] ? gpu.joberr :
				      (gpu.why[0] ? gpu.why : "not run"));
		}
		exits(gpu.responded ? nil : "noprobe");
	}

	if(gpu.responded)
		print("HARVEY-ARM64 GPU PROBE %s id 0x%ux rev 0x%ux\n",
		      model(gpu.id), gpu.id, gpu.rev);
	else
		print("HARVEY-ARM64 GPU PROBE FAIL %s\n",
		      gpu.why[0] ? gpu.why : "no response");
	s = drvsrv("gpu", files, nelem(files));
	if(s == nil)
		drvfail("gpufs: cannot build 9P tree");
	drvsrvpost(s);
	drvhealthrun("gpufs");
}
