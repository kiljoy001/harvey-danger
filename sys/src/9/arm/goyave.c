/*
 * This file is part of the Harvey operating system. It is subject to the
 * license terms of the GNU GPL v2 in the top-level LICENSE.gpl file.
 *
 * goyave (Samsung SM-T113, Spreadtrum SC8830) early console.
 *
 * The bootloader programs the panel and leaves a 1024x600 framebuffer at
 * 0x9eef4000 (the stock cmdline carries lcd_base=9eef4000).  Until the
 * display driver exists, that inherited framebuffer is the only output
 * channel that does not need a cable, so mirror the kernel console into
 * it: colour bars prove the mapping and the text proves the console.
 *
 * The pixel format is 32-bit with the bytes in memory as R,G,B,X (what
 * the Android gralloc buffer held: 0x381e11ff for the brown theme).
 */
#include "u.h"
#include "mem.h"
#include "arm.h"
#include "font8x16.h"

enum {
	Fbcols	= 8,
	Fbrows	= 16,
	Fbtop	= 340,		/* text area starts below the stripes */
};

static int fbx, fby;

static void
fbpix(int x, int y, u32 rgb)
{
	u16 v;

	if(x < 0 || y < 0 || x >= FBW || y >= FBH)
		return;
	/* The bootloader programs the panel and leaves an RGB565 logo
	 * buffer at lcd_base (the vendor kernel's sprdfb_dispc_logo_proc
	 * sizes it width*height*2 and comments "should be rgb565"). */
	v = (u16)(((rgb >> 19) & 0x1f) << 11 |
		  ((rgb >> 10) & 0x3f) << 5 |
		  ((rgb >> 3) & 0x1f));
	*(volatile u16*)(FBASE + (u32)y * FBSTRIDE + (u32)x * 2) = v;
}

static void
fbfill(int x0, int y0, int w, int h, u32 rgb)
{
	int x, y;

	for(y = y0; y < y0 + h; y++)
		for(x = x0; x < x0 + w; x++)
			fbpix(x, y, rgb);
}

/* Move the text area up one row and clear the new bottom row.  The
 * framebuffer is device memory, so this is a plain byte copy. */
static void
fbscroll(void)
{
	u8 *p;
	int y, x;

	/* Word copies: the buffer is 16 bits per pixel and FBW is even,
	 * so a row is a whole number of 32-bit words. */
	for(y = Fbtop; y + Fbrows < FBH; y++){
		p = (u8*)(FBASE + (u32)y * FBSTRIDE);
		for(x = 0; x < FBW / 2; x++)
			((u32*)p)[x] = ((u32*)(p + Fbrows * FBSTRIDE))[x];
	}
	fbfill(0, FBH - Fbrows, FBW, Fbrows, 0x101010);
	fby = FBH - Fbrows;
	if(fby < Fbtop)
		fby = Fbtop;
}

void
fbputc(int c)
{
	int i, b;

	if(c == '\n'){
		fbx = 0;
		fby += Fbrows;
		if(fby + Fbrows > FBH)
			fbscroll();
		return;
	}
	if(c == '\r'){
		fbx = 0;
		return;
	}
	if(c == '\t'){
		fbx = (fbx + Fbcols * 8) & ~(Fbcols - 1);
		return;
	}
	if(c < 32 || c > 127)
		c = '?';
	if(fbx + Fbcols > FBW){
		fbx = 0;
		fby += Fbrows;
		if(fby + Fbrows > FBH)
			fbscroll();
	}
	for(i = 0; i < Fbrows; i++){
		b = font8x16[(c - 32) * 16 + i];
		for(int bit = 0; bit < 8; bit++)
			if(b & (0x80 >> bit))
				fbpix(fbx + bit, fby + i, 0xd8a37b);
	}
	fbx += Fbcols;
}

void
fbputs(char *s)
{
	while(*s)
		fbputc(*s++);
}

/* Labelled stripes: the white text stays white under any channel
 * permutation, so what each stripe *looks* like names the order. */
static struct {
	char *name;
	u32 rgb;
} stripes[] = {
	{ "RED",	0xff0000 },
	{ "GREEN",	0x00ff00 },
	{ "BLUE",	0x0000ff },
	{ "WHITE",	0xffffff },
	{ "YELLOW",	0xffff00 },
	{ "CYAN",	0x00ffff },
};

void
fbinit(void)
{
	int i, w;

	fbfill(0, 0, FBW, FBH, 0x101010);
	w = FBW / 6;
	for(i = 0; i < 6; i++){
		fbfill(i * w, 0, w - 4, 320, stripes[i].rgb);
		fbx = i * w + 8;
		fby = 16;
		fbputs(stripes[i].name);
		fbx = i * w + 8;
		fby = 296;
		fbputs(stripes[i].name);
	}
	fbx = 8;
	fby = Fbtop;
}
