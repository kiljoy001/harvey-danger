/*
 * This file is part of the Harvey operating system. It is subject to the
 * license terms of the GNU GPL v2 in the top-level LICENSE.gpl file.
 *
 * ELF32 (ARM) program loader.
 *
 * Two entry points:
 *
 *   arm32elfload(image, n, &sp)   map a whole image into the current
 *                                 process as real segments and return
 *                                 its entry point (boot self-test).
 *
 *   elf32ldseg(c, &entry, &ldseg, mach, pgsz)
 *                                 exec's loader hook: describe the image's
 *                                 PT_LOAD segments to execac.
 */
#include "u.h"
#include "../port/lib.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"
#include "../port/error.h"
#include "arm.h"

enum {
	EM_ARM		= 40,
	ET_EXEC		= 2,
	PT_LOAD		= 1,
	PF_X		= 1,
	PF_W		= 2,
	PF_R		= 4,

	Ehdr32		= 52,
	Phdr32		= 32,
	Maxload		= 16,
};

typedef struct Load Load;
struct Load {
	u32 off, va, fsz, msz, fl, al;
};

static u16
get16(u8 *p)
{
	return (u16)p[0] | (u16)p[1]<<8;
}

static u32
get32(u8 *p)
{
	return (u32)p[0] | (u32)p[1]<<8 | (u32)p[2]<<16 | (u32)p[3]<<24;
}

static int
elf32ok(u8 *ident, usize n)
{
	if(n < Ehdr32)
		return 0;
	if(ident[0] != 0x7f || ident[1] != 'E' || ident[2] != 'L' ||
	   ident[3] != 'F')
		return 0;
	if(ident[4] != 1 || ident[5] != 1)	/* ELFCLASS32, LSB */
		return 0;
	if(get16(ident+16) != ET_EXEC || get16(ident+18) != EM_ARM)
		return 0;
	return 1;
}

/*
 * lld emits the ELF headers as a read-only PT_LOAD at the same address
 * as the first text segment.  It contributes nothing at run time, and
 * two segments over one address range would shadow each other, so drop
 * a load that is contained in another with stronger permissions.
 */
static int
covered(Load *ld, int n, int i)
{
	int j;

	for(j = 0; j < n; j++){
		if(j == i)
			continue;
		/*
		 * Any non-executable load that overlaps an executable one
		 * is the header page lld puts at the text address; the
		 * code is what belongs there at run time.
		 */
		if(ld[i].va >= ld[j].va + ld[j].msz ||
		   ld[i].va + ld[i].msz <= ld[j].va)
			continue;
		if((ld[j].fl & PF_X) != 0 && (ld[i].fl & PF_X) == 0)
			return 1;
	}
	return 0;
}

static int
collect(Load *ld, int *np, u8 *ph, u32 phnum, u32 phentsize, usize n, u32 vaend)
{
	int nl;
	u32 i;

	nl = 0;
	for(i = 0; i < phnum; i++, ph += phentsize){
		if(get32(ph+0) != PT_LOAD)
			continue;
		if(nl >= Maxload)
			return -1;
		ld[nl].off = get32(ph+4);
		ld[nl].va = get32(ph+8);
		ld[nl].fsz = get32(ph+16);
		ld[nl].msz = get32(ph+20);
		ld[nl].fl = get32(ph+24);
		ld[nl].al = get32(ph+28);
		if(ld[nl].msz < ld[nl].fsz || ld[nl].off + ld[nl].fsz > n)
			return -1;
		if(ld[nl].va + ld[nl].msz < ld[nl].va ||
		   ld[nl].va + ld[nl].msz > vaend)
			return -1;
		nl++;
	}
	*np = nl;
	return 0;
}

static int
typeflags(u32 fl)
{
	int t;

	t = SG_LOAD;
	if(fl & PF_R)
		t |= SG_READ;
	if(fl & PF_W)
		t |= SG_WRITE;
	if(fl & PF_X)
		t |= SG_EXEC;
	return t;
}

/*
 * Map a complete ELF32 image into the current process and give it a
 * stack segment below USTKTOP.  Returns the entry point, or 0.
 */
u32
arm32elfload(u8 *image, usize n, u32 *newsp)
{
	Proc *up = externup();
	Load ld[Maxload];
	u32 entry, phoff, phnum, phentsize, i, si;
	u32 vaddr, offset, filesz, memsz, flags, base, off, npages, v, va0, va1, fend;
	Segment *s;
	Page *pg;
	u8 *ph, *dst;
	int j, nl;

	if(!elf32ok(image, n))
		return 0;

	entry = get32(image+24);
	phoff = get32(image+28);
	phentsize = get16(image+42);
	phnum = get16(image+44);
	if(phentsize != Phdr32 || phnum == 0 || phnum > Maxload ||
	   phoff + phnum*phentsize > n)
		return 0;
	if(collect(ld, &nl, image+phoff, phnum, phentsize, n, USTKTOP) < 0)
		return 0;

	si = 0;
	for(j = 0; j < nl; j++){
		if(covered(ld, nl, j))
			continue;
		offset = ld[j].off;
		vaddr = ld[j].va;
		filesz = ld[j].fsz;
		memsz = ld[j].msz;
		flags = ld[j].fl;

		base = vaddr & ~(PGSZ-1);
		off = vaddr - base;
		npages = (off + memsz + PGSZ - 1) / PGSZ;
		if(si >= NSEG-1)
			return 0;
		s = newsegsz(typeflags(flags), base, npages, PGSZ);
		if(s == nil)
			return 0;
		s->color = up->color;
		up->seg[si++] = s;

		for(v = base; v < base + npages*PGSZ; v += PGSZ){
			pg = newpage(1, nil, v, PGSZ, -1);
			if(pg == nil)
				return 0;
			va0 = v > vaddr ? v : vaddr;
			va1 = v + PGSZ;
			fend = vaddr + filesz;
			if(va1 > fend)
				va1 = fend;
			if(va0 < va1){
				dst = (u8*)KADDR(pg->pa) + (va0 - v);
				memmove(dst, image + offset + (va0 - vaddr), va1 - va0);
			}
			segpage(s, pg);
		}
	}

	s = newsegsz(SG_STACK|SG_READ|SG_WRITE, USTKTOP-PGSZ, 1, PGSZ);
	if(s == nil || si >= NSEG)
		return 0;
	s->color = up->color;
	up->seg[si++] = s;
	pg = newpage(1, nil, USTKTOP-PGSZ, PGSZ, -1);
	if(pg == nil)
		return 0;
	segpage(s, pg);

	*newsp = USTKTOP - 16;
	arm32cacheflush();
	dcachecleanall();
	return entry;
}

/*
 * exec's loader hook.  Reads the header and program headers from the
 * file and fills one Ldseg per PT_LOAD segment for execac.
 */
int
elf32ldseg(Chan *c, usize *entryp, Ldseg **rp, char *mach, u32 minpgsz)
{
	Proc *up = externup();
	Load ld[Maxload];
	u8 ehdr[Ehdr32], *phbuf;
	Ldseg *ldseg;
	u32 entry, phoff, phnum, phentsize, si, i;
	int n, nl, j;

	USED(mach);			/* EM_ARM is checked instead */
	if(minpgsz < PGSZ || (minpgsz & (minpgsz-1)) != 0)
		return 0;
	if(c->dev->read(c, ehdr, sizeof ehdr, 0) != sizeof ehdr)
		return -1;
	if(!elf32ok(ehdr, sizeof ehdr))
		return -1;

	entry = get32(ehdr+24);
	phoff = get32(ehdr+28);
	phentsize = get16(ehdr+42);
	phnum = get16(ehdr+44);
	if(phentsize != Phdr32 || phnum == 0 || phnum > Maxload)
		return 0;

	phbuf = malloc(phnum * Phdr32);
	if(phbuf == nil)
		error(Enomem);
	if(waserror()){
		free(phbuf);
		nexterror();
	}
	n = c->dev->read(c, phbuf, phnum * Phdr32, phoff);
	if(n != phnum * Phdr32 || collect(ld, &nl, phbuf, phnum, phentsize,
	    (usize)-1, USTKTOP) < 0){
		free(phbuf);
		poperror();
		return 0;
	}

	si = 0;
	for(j = 0; j < nl; j++)
		if(!covered(ld, nl, j))
			si++;
	if(si == 0){
		free(phbuf);
		poperror();
		return 0;
	}

	ldseg = malloc(si * sizeof ldseg[0]);
	if(ldseg == nil){
		free(phbuf);
		poperror();
		error(Enomem);
	}
	memset(ldseg, 0, si * sizeof ldseg[0]);

	si = 0;
	for(j = 0; j < nl; j++){
		u32 baseoff;

		if(covered(ld, nl, j))
			continue;
		if(ld[j].al == 0 || (ld[j].al & (ld[j].al-1)) != 0 ||
		   ld[j].al < minpgsz){
			print("elf32ldseg: bad align %ux\n", ld[j].al);
			goto bad;
		}
		if((ld[j].off & (ld[j].al-1)) != (ld[j].va & (ld[j].al-1))){
			print("elf32ldseg: va/file offset mismatch\n");
			goto bad;
		}
		baseoff = ld[j].off & (minpgsz-1);
		ldseg[si].type = typeflags(ld[j].fl);
		ldseg[si].pgsz = minpgsz;
		ldseg[si].memsz = ld[j].msz;
		ldseg[si].filesz = ld[j].fsz;
		ldseg[si].pg0fileoff = ld[j].off & ~(minpgsz-1);
		ldseg[si].pg0vaddr = ld[j].va & ~(minpgsz-1);
		ldseg[si].pg0off = baseoff;
		si++;
	}

	free(phbuf);
	poperror();
	*entryp = entry;
	*rp = ldseg;
	return si;

bad:
	free(ldseg);
	free(phbuf);
	poperror();
	return 0;
}
