/*
 * Host test for the arm32 FDT reader.
 *
 *   cc -Wall -Wextra -I sys/src/9/arm -o /tmp/t test_fdt.c fdt.c && /tmp/t
 *
 * The first argument is the goyave DTB the bootloader passes
 * (ports/goyave/upstream/goyave-stock.dtb).  An optional second argument
 * is a QEMU virt DTB (`qemu-system-arm -M virt,dumpdtb=FILE`).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fdt.h"

static int fails;

static void
check(char *what, int got, int want)
{
	if(got != want){
		printf("FAIL %-24s got %d want %d\n", what, got, want);
		fails++;
	}
}

static void
checkstr(char *what, const char *got, const char *want)
{
	if(strcmp(got, want) != 0){
		printf("FAIL %-24s got '%s' want '%s'\n", what, got, want);
		fails++;
	}
}

static unsigned char *
slurp(const char *path, unsigned *len)
{
	FILE *f;
	unsigned char *b;
	long n;

	f = fopen(path, "rb");
	if(f == NULL)
		return NULL;
	fseek(f, 0, SEEK_END);
	n = ftell(f);
	fseek(f, 0, SEEK_SET);
	if(n <= 0){
		fclose(f);
		return NULL;
	}
	b = malloc(n);
	if(b != NULL && fread(b, 1, n, f) != (size_t)n){
		free(b);
		b = NULL;
	}
	fclose(f);
	*len = b != NULL ? (unsigned)n : 0;
	return b;
}

static Fdtdev *
find(Fdtinfo *fi, const char *name)
{
	unsigned i;

	for(i = 0; i < fi->ndev; i++)
		if(strcmp(fi->dev[i].name, name) == 0)
			return &fi->dev[i];
	return NULL;
}

static int
hasclass(Fdtinfo *fi, unsigned clas)
{
	unsigned i;

	for(i = 0; i < fi->ndev; i++)
		if(fi->dev[i].clas == clas)
			return 1;
	return 0;
}

int
main(int argc, char **argv)
{
	Fdtinfo fi;
	unsigned char *b;
	unsigned len;
	Fdtdev *d;

	if(argc < 2){
		printf("usage: %s goyave.dtb [virt.dtb]\n", argv[0]);
		return 2;
	}

	/* The goyave DTB: model and root compatible from the stock image. */
	b = slurp(argv[1], &len);
	if(b == NULL){
		printf("SKIP: cannot read %s\n", argv[1]);
		return 0;
	}
	check("goyave parse", fdtparse(b, len, &fi), 0);
	checkstr("goyave model", fi.model, "Spreadtrum SP7730G board");
	checkstr("goyave compatible", fi.compat, "sprd,scx35");
	check("goyave ram", fi.rambase != 0 && fi.ramsize != 0, 1);
	check("goyave units", fi.ndev > 4, 1);
	check("goyave uart", hasclass(&fi, Fdtclassuart), 1);
	check("goyave gic", hasclass(&fi, Fdtclassgic), 1);
	check("goyave timer", hasclass(&fi, Fdtclasstimer), 1);
	d = find(&fi, "uart@f5360000");
	if(d == NULL){
		printf("FAIL no uart@f5360000\n");
		fails++;
	}else{
		check("uart base", (int)d->base, 0xf5360000);
		check("uart size", (int)d->size, 0x1000);
	}
	/*
	 * The touch node is an i2c child: reg = <0x48> with the parent's
	 * #size-cells = <0>.  It must still become a #P unit (the driver
	 * queues raw packets to it by compatible), so the parser has to
	 * accept a size-less reg.
	 */
	d = find(&fi, "mms_ts@48");
	if(d == NULL){
		printf("FAIL no mms_ts@48\n");
		fails++;
	}else{
		check("touch base", (int)d->base, 0x48);
		check("touch size", (int)d->size, 0);
		check("touch class", (int)d->clas, Fdtclasstouch);
	}
	free(b);

	/* Optional: a QEMU virt DTB, the units the virt board exposes. */
	if(argc >= 3){
		b = slurp(argv[2], &len);
		if(b == NULL){
			printf("SKIP: cannot read %s\n", argv[2]);
		}else{
			check("virt parse", fdtparse(b, len, &fi), 0);
			checkstr("virt compatible", fi.compat, "linux,dummy-virt");
			check("virt uart", hasclass(&fi, Fdtclassuart), 1);
			check("virt virtio", hasclass(&fi, Fdtclassvirtio), 1);
			check("virt gic", hasclass(&fi, Fdtclassgic), 1);
			check("virt timer", hasclass(&fi, Fdtclasstimer), 1);
			d = find(&fi, "virtio_mmio@a000000");
			if(d == NULL){
				printf("FAIL no virtio_mmio@a000000\n");
				fails++;
			}else{
				check("virtio base", (int)d->base, 0xa000000);
				check("virtio size", (int)d->size, 0x200);
				check("virtio irq", (int)d->irq, 48);
			}
			free(b);
		}
	}

	if(fails)
		printf("%d fdt case(s) FAILED\n", fails);
	else
		printf("all fdt cases PASS\n");
	return fails != 0;
}
