/*
 * This file is part of the Harvey operating system. It is subject to the
 * license terms of the GNU GPL v2 in the top-level LICENSE.gpl file.
 *
 * ELF32 (ARM) program loader.
 *
 * This is the parser the exec path needs, plus enough mapping to run an
 * embedded image today: each PT_LOAD segment gets pages from the physical
 * allocator, is copied (and zero-filled to memsz), and is mapped into the
 * calling process with mmuput().
 */
#include "u.h"
#include "../port/lib.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"
#include "arm.h"

enum {
	EM_ARM		= 40,
	ET_EXEC		= 2,
	PT_LOAD		= 1,
	PF_X		= 1,
	PF_W		= 2,
	PF_R		= 4,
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

/*
 * Map one PT_LOAD segment.  Returns 0 on success.
 */
static int
loadseg(u8 *image, usize n, u32 offset, u32 vaddr, u32 filesz, u32 memsz, u32 flags)
{
	u32 page, end, v;
	u8 *dst;

	if(memsz < filesz || offset + filesz > n)
		return -1;
	if(vaddr + memsz < vaddr || vaddr + memsz > USTKTOP)
		return -1;

	end = vaddr + memsz;
	for(v = vaddr & ~(PGSZ-1); v < end; v += PGSZ){
		Page *pg;

		pg = newpage(1, nil, 0, PGSZ, -1);
		if(pg == nil)
			return -1;
		page = pg->pa;

		/*
		 * Copy the file bytes that land in this page.  Work in
		 * virtual addresses, then translate to the file offset:
		 *   va - vaddr + offset
		 */
		{
			u32 va0, va1, fend;

			va0 = v > vaddr ? v : vaddr;
			va1 = v + PGSZ;
			fend = vaddr + filesz;
			if(va1 > fend)
				va1 = fend;
			if(va0 < va1){
				dst = (u8*)KADDR(page) + (va0 - v);
				memmove(dst, image + offset + (va0 - vaddr),
					va1 - va0);
			}
		}
		mmuput(v, pg, PTEVALID | PTEWRITE |
		    ((flags & PF_X) ? 0 : PTENOEXEC));
	}
	return 0;
}

/*
 * Validate an ELF32 ARM executable and map it into the current process.
 * Returns the entry point, or 0 on failure.
 */
u32
arm32elfload(u8 *image, usize n, u32 *newsp)
{
	u32 entry, phoff, phnum, phentsize, i;
	u32 vaddr, offset, filesz, memsz, flags;
	Page *stk;
	u8 *ph;

	if(n < 52 || image[0] != 0x7f || image[1] != 'E' ||
	   image[2] != 'L' || image[3] != 'F')
		return 0;
	if(image[4] != 1 || image[5] != 1)	/* ELFCLASS32, LSB */
		return 0;
	if(get16(image+16) != ET_EXEC || get16(image+18) != EM_ARM)
		return 0;

	entry = get32(image+24);
	phoff = get32(image+28);
	phentsize = get16(image+42);
	phnum = get16(image+44);
	if(phentsize != 32 || phnum == 0 || phnum > 16 ||
	   phoff + phnum*phentsize > n)
		return 0;

	ph = image + phoff;
	for(i = 0; i < phnum; i++, ph += phentsize){
		if(get32(ph+0) != PT_LOAD)
			continue;
		offset = get32(ph+4);
		vaddr = get32(ph+8);
		filesz = get32(ph+16);
		memsz = get32(ph+20);
		flags = get32(ph+24);
		if(loadseg(image, n, offset, vaddr, filesz, memsz, flags) != 0)
			return 0;
	}

	/* one page of user stack just below USTKTOP */
	stk = newpage(1, nil, 0, PGSZ, -1);
	if(stk == nil)
		return 0;
	mmuput(USTKTOP - PGSZ, stk, PTEVALID|PTEWRITE);

	*newsp = USTKTOP - 16;
	arm32cacheflush();
	dcachecleanall();
	return entry;
}
