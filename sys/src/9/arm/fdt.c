/*
 * Flattened-device-tree reader for the arm32 #P unit table.
 *
 * See fdt.h.  The format is the Devicetree Specification's flattened
 * blob: a big-endian header, a struct block of FDT_BEGIN_NODE /
 * FDT_PROP / FDT_END_NODE tokens, and a strings block.  Property cell
 * widths follow the parent's #address-cells/#size-cells.
 *
 * Nothing here is board-specific.  The goyave DTB is the Spreadtrum
 * one the bootloader passes (ports/goyave/upstream/goyave-stock.dtb);
 * the QEMU virt DTB is produced by `-M virt,dumpdtb`.
 *
 * No libc and no kernel types, so the same object links into the kernel
 * and into util/arm/test_fdt.c.
 */
#include "fdt.h"

/* The boot unit table, filled once by arm32main() from the loader DTB. */
Fdtinfo fdtinfo;

enum {
	Fdtmagic	= 0xd00dfeed,

	Fdtbeginnode	= 1,
	Fdtendnode	= 2,
	Fdtprop		= 3,
	Fdtnop		= 4,
	Fdtend		= 9,

	Maxdepth	= 16,
};

static unsigned
be32(const unsigned char *p)
{
	return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 |
		(unsigned)p[2] << 8 | (unsigned)p[3];
}

static unsigned
slen(const char *s)
{
	unsigned n = 0;

	while(s[n] != 0)
		n++;
	return n;
}

static int
scmp(const char *a, const char *b)
{
	while(*a != 0 && *a == *b){
		a++;
		b++;
	}
	return (unsigned char)*a - (unsigned char)*b;
}

static int
sncmp(const char *a, const char *b, unsigned n)
{
	while(n-- > 0 && *a != 0 && *a == *b){
		a++;
		b++;
	}
	return n == (unsigned)-1 ? 0 : (unsigned char)*a - (unsigned char)*b;
}

static void
scpy(char *d, const char *s, int n)
{
	int i;

	for(i = 0; i < n - 1 && s[i] != 0; i++)
		d[i] = s[i];
	d[i] = 0;
}

/* Copy the first NUL-terminated string of a property. */
static void
firststring(char *dst, int n, const unsigned char *p, unsigned len)
{
	int i;

	for(i = 0; i < n - 1 && (unsigned)i < len && p[i] != 0; i++)
		dst[i] = p[i];
	dst[i] = 0;
}

static int
compatclass(const char *c)
{
	static const struct {
		const char *s;
		int clas;
	} tab[] = {
		/* QEMU virt DTB (qemu -M virt,dumpdtb): pl011, pl031, pl061,
		 * the a15 GIC and the armv7 timer. */
		{ "arm,pl011", Fdtclassuart },
		{ "arm,pl031", Fdtclassrtc },
		{ "arm,pl061", Fdtclassgpio },
		{ "virtio,mmio", Fdtclassvirtio },
		{ "arm,cortex-a15-gic", Fdtclassgic },
		{ "arm,gic-400", Fdtclassgic },
		{ "arm,gic-v3", Fdtclassgic },
		{ "arm,armv7-timer", Fdtclasstimer },
		{ "arm,armv8-timer", Fdtclasstimer },
		{ "simple-bus", Fdtclassbus },
		{ "qemu,platform", Fdtclassbus },
		/* goyave stock DTB (ports/goyave/upstream/stockk/dt/
		 * stock.dts): the compatible strings of the SC8830 nodes. */
		{ "sprd,serial", Fdtclassuart },
		{ "sprd,uart", Fdtclassuart },
		{ "sprd,i2c", Fdtclassi2c },
		{ "sprd,sprd-spi", Fdtclassspi },
		{ "sprd,sdhci-shark", Fdtclassmmc },
		{ "sprd,usb", Fdtclassusb },
		{ "sprd,rtc", Fdtclassrtc },
		{ "sprd,watchdog", Fdtclasswdt },
		{ "sprd,sprd_iommu", Fdtclassiommu },
		{ "sprd,sprdfb", Fdtclassvop },
		{ "sprd,mali-utgard", Fdtclassgpu },
		{ "sprd,sprd_rotation", Fdtclassrga },
		{ "sprd,scx35-timer", Fdtclasstimer },
		{ "sprd,d-gpio-gpio", Fdtclassgpio },
		{ "sprd,a-gpio-gpio", Fdtclassgpio },
		{ "sprd,d-eic-gpio", Fdtclassgpio },
		{ "sprd,a-eic-gpio", Fdtclassgpio },
		{ "sprd,scx35", Fdtclasssoc },
		/* An i2c child with reg=<addr>; the kernel owns the bus. */
		{ "melfas,mms_ts", Fdtclasstouch },
	};
	const char *s;
	unsigned i, n;

	for(i = 0; i < sizeof tab / sizeof tab[0]; i++){
		n = slen(tab[i].s);
		if(sncmp(c, tab[i].s, n) == 0)
			return tab[i].clas;
	}
	/* Compatible properties are strings NUL-separated back to back. */
	for(s = c; *s != 0; s += slen(s) + 1)
		for(i = 0; i < sizeof tab / sizeof tab[0]; i++){
			n = slen(tab[i].s);
			if(sncmp(s, tab[i].s, n) == 0)
				return tab[i].clas;
		}
	return Fdtclassnone;
}

const char *
fdtclassname(unsigned clas)
{
	static const char *names[] = {
	[Fdtclassnone] = "other",
	[Fdtclassuart] = "uart",
	[Fdtclassi2c] = "i2c",
	[Fdtclassspi] = "spi",
	[Fdtclassgpio] = "gpio",
	[Fdtclasspwm] = "pwm",
	[Fdtclassgmac] = "gmac",
	[Fdtclassmmc] = "mmc",
	[Fdtclassusb] = "usb",
	[Fdtclasspcie] = "pcie",
	[Fdtclasssaradc] = "saradc",
	[Fdtclasstsadc] = "tsadc",
	[Fdtclasswdt] = "wdt",
	[Fdtclassrng] = "rng",
	[Fdtclassi2s] = "i2s",
	[Fdtclasscru] = "cru",
	[Fdtclassgrf] = "grf",
	[Fdtclassnpu] = "npu",
	[Fdtclassgpu] = "gpu",
	[Fdtclassvop] = "vop",
	[Fdtclasshdmi] = "hdmi",
	[Fdtclassdsi] = "dsi",
	[Fdtclassedp] = "edp",
	[Fdtclasssfc] = "sfc",
	[Fdtclassvpu] = "vpu",
	[Fdtclassiommu] = "iommu",
	[Fdtclasspower] = "power",
	[Fdtclassrtc] = "rtc",
	[Fdtclassrga] = "rga",
	[Fdtclasscrypto] = "crypto",
	[Fdtclasstouch] = "touch",
	[Fdtclassvirtio] = "virtio",
	[Fdtclassgic] = "gic",
	[Fdtclasstimer] = "timer",
	[Fdtclassbus] = "bus",
	[Fdtclasssoc] = "soc",
	};

	if(clas >= sizeof names / sizeof names[0] || names[clas] == 0)
		return "other";
	return names[clas];
}

/*
 * First reg window, with the parent's cell widths.  The arms in reach are
 * below 4 GiB; a high word that is not zero is rejected rather than
 * truncated silently.
 */
static int
readcells(const unsigned char *p, unsigned len, unsigned acells,
	unsigned scells, unsigned *base, unsigned *size)
{
	unsigned o;

	if((acells != 1 && acells != 2) || scells > 2)
		return -1;
	if(len < (acells + scells) * 4)
		return -1;
	if(acells == 1)
		*base = be32(p);
	else{
		if(be32(p) != 0)
			return -1;
		*base = be32(p + 4);
	}
	/* An i2c/spi child has only an address: reg = <0x48> under a parent
	 * with #size-cells = <0>.  It must still become a unit, so the touch
	 * driver can queue packets to it by compatible. */
	if(scells == 0){
		*size = 0;
		return 0;
	}
	o = acells * 4;
	if(scells == 1)
		*size = be32(p + o);
	else{
		if(be32(p + o) != 0)
			return -1;
		*size = be32(p + o + 4);
	}
	return 0;
}

/* Interrupt specifier to GIC ID: SPI is 32+n, PPI is 16+n (arm32 GIC). */
static int
readirq(const unsigned char *p, unsigned len, unsigned *irq)
{
	unsigned type, n;

	if(len >= 12){
		type = be32(p);
		n = be32(p + 4);
	}else if(len >= 8){
		type = 0;
		n = be32(p);
	}else
		return -1;
	if(type == 0)
		*irq = 32 + n;
	else if(type == 1)
		*irq = 16 + n;
	else
		return -1;
	return 0;
}

int
fdtparse(void *dtbp, unsigned len, Fdtinfo *out)
{
	/* Parsed once at boot: state lives in BSS, not on the boot stack. */
	static char names[Maxdepth][Maxfdtname];
	static char compats[Maxdepth][Maxfdtcompat];
	static unsigned regoff[Maxdepth], irqoff[Maxdepth];
	static unsigned reglen[Maxdepth], irqlen[Maxdepth];

	unsigned char *d = dtbp, *str;
	unsigned total, offstruct, offstr, size_dtstr;
	unsigned off, depth, tok, plen, nameoff;
	unsigned acells[Maxdepth], scells[Maxdepth];
	char pname[32];
	unsigned base, size, irqv;
	Fdtdev *dv;
	unsigned i;

	for(i = 0; i < sizeof *out; i++)
		((char *)out)[i] = 0;
	if(d == 0 || len < 40 || be32(d) != Fdtmagic)
		return -1;

	total = be32(d + 4);
	if(total < 40 || total > len)
		return -1;
	offstruct = be32(d + 8);
	offstr = be32(d + 12);
	size_dtstr = be32(d + 32);	/* size_dt_strings, DT spec 5.2 */
	if(offstruct + 4 > total || offstr + size_dtstr > total)
		return -1;
	str = d + offstr;

	off = offstruct;
	depth = 0;
	acells[0] = 2;
	scells[0] = 2;

	while(off + 4 <= total){
		tok = be32(d + off);
		off += 4;
		switch(tok){
		case Fdtbeginnode:
			if(depth + 1 >= Maxdepth)
				return -1;
			depth++;
			firststring(names[depth], sizeof names[depth],
			    d + off, total - off);
			off += slen(names[depth]) + 1;
			off = (off + 3) & ~3u;
			acells[depth] = acells[depth - 1];
			scells[depth] = scells[depth - 1];
			compats[depth][0] = 0;
			regoff[depth] = irqoff[depth] = ~0u;
			reglen[depth] = irqlen[depth] = 0;
			break;
		case Fdtendnode:
			if(depth == 0)
				return 0;
			base = size = irqv = 0;
			if(regoff[depth] != ~0u)
				readcells(d + regoff[depth], reglen[depth],
				    acells[depth - 1], scells[depth - 1],
				    &base, &size);
			if(irqoff[depth] != ~0u)
				readirq(d + irqoff[depth], irqlen[depth], &irqv);
			if(sncmp(names[depth], "memory", 6) == 0 &&
			   size != 0 && out->rambase == 0){
				out->rambase = base;
				out->ramsize = size;
			}
			if((base != 0 || size != 0 || irqv != 0) &&
			   compats[depth][0] != 0 && out->ndev < Maxfdtdev){
				dv = &out->dev[out->ndev];
				for(i = 0; i < sizeof *dv; i++)
					((char *)dv)[i] = 0;
				scpy(dv->name, names[depth], sizeof dv->name);
				scpy(dv->compat, compats[depth],
				    sizeof dv->compat);
				dv->base = base;
				dv->size = size;
				dv->irq = irqv;
				dv->clas = compatclass(compats[depth]);
				out->ndev++;
			}
			depth--;
			break;
		case Fdtprop:
			if(off + 8 > total)
				return -1;
			plen = be32(d + off);
			nameoff = be32(d + off + 4);
			off += 8;
			if(off + plen > total || nameoff >= size_dtstr)
				return -1;
			firststring(pname, sizeof pname, str + nameoff,
			    size_dtstr - nameoff);
			if(scmp(pname, "compatible") == 0){
				firststring(compats[depth],
				    sizeof compats[depth], d + off, plen);
				if(depth == 1)
					scpy(out->compat, compats[depth],
					    sizeof out->compat);
			}else if(scmp(pname, "model") == 0){
				if(depth == 1)
					firststring(out->model,
					    sizeof out->model, d + off, plen);
			}else if(scmp(pname, "reg") == 0){
				regoff[depth] = off;
				reglen[depth] = plen;
			}else if(scmp(pname, "interrupts") == 0){
				irqoff[depth] = off;
				irqlen[depth] = plen;
			}else if(scmp(pname, "#address-cells") == 0 && plen >= 4){
				acells[depth] = be32(d + off);
			}else if(scmp(pname, "#size-cells") == 0 && plen >= 4){
				scells[depth] = be32(d + off);
			}
			off += plen;
			off = (off + 3) & ~3u;
			break;
		case Fdtnop:
			break;
		case Fdtend:
			return 0;
		default:
			return -1;
		}
	}
	return -1;
}
