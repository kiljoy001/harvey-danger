#ifndef HARVEY_ARM_FDT_H
#define HARVEY_ARM_FDT_H

/*
 * Small flattened-device-tree reader for the arm32 #P unit table.
 *
 * The DTB arrives in r2 from the loader (sys/src/9/arm/l.S:46,57).  On
 * QEMU virt that is the DTB QEMU builds from -M virt (see
 * `qemu-system-arm -M virt,dumpdtb=FILE`); on goyave it is the Spreadtrum
 * DTB the bootloader passes (model "Spreadtrum SP7730G board", root
 * compatible "sprd,scx35").
 *
 * Only what #P needs is decoded: node name, first compatible string,
 * the first reg window, the first interrupt, and a coarse class.  No
 * device-specific drivers and no 64-bit address model: the arms of
 * interest are all below 4 GiB, so 64-bit cells are truncated after
 * bounds checks.
 *
 * No kernel types: the same object is linked into the kernel and into
 * util/arm/test_fdt.c.
 */

enum {
	Maxfdtdev	= 192,
	Maxfdtname	= 40,
	Maxfdtcompat	= 64,
};

enum {
	Fdtclassnone = 0,
	Fdtclassuart,
	Fdtclassi2c,
	Fdtclassspi,
	Fdtclassgpio,
	Fdtclasspwm,
	Fdtclassgmac,
	Fdtclassmmc,
	Fdtclassusb,
	Fdtclasspcie,
	Fdtclasssaradc,
	Fdtclasstsadc,
	Fdtclasswdt,
	Fdtclassrng,
	Fdtclassi2s,
	Fdtclasscru,
	Fdtclassgrf,
	Fdtclassnpu,
	Fdtclassgpu,
	Fdtclassvop,
	Fdtclasshdmi,
	Fdtclassdsi,
	Fdtclassedp,
	Fdtclasssfc,
	Fdtclassvpu,
	Fdtclassiommu,
	Fdtclasspower,
	Fdtclassrtc,
	Fdtclassrga,
	Fdtclasscrypto,
	Fdtclasstouch,
	/* Classes that only the virtual board needs. */
	Fdtclassvirtio,
	Fdtclassgic,
	Fdtclasstimer,
	Fdtclassbus,
	Fdtclasssoc,
};

typedef struct Fdtdev Fdtdev;
struct Fdtdev {
	char name[Maxfdtname];
	char compat[Maxfdtcompat];
	unsigned base;
	unsigned size;
	unsigned irq;
	unsigned clas;
};

typedef struct Fdtinfo Fdtinfo;
struct Fdtinfo {
	unsigned rambase;
	unsigned ramsize;
	char model[64];
	char compat[96];
	unsigned ndev;
	Fdtdev dev[Maxfdtdev];
};

/* Parse a DTB image in memory; returns 0, or -1 if it is not a DTB. */
extern Fdtinfo fdtinfo;
int fdtparse(void *dtb, unsigned len, Fdtinfo *out);
const char *fdtclassname(unsigned clas);

#endif
