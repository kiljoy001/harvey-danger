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
};

static int fbx, fby;

static void
fbpix(int x, int y, u32 rgb)
{
	volatile u8 *p;

	if(x < 0 || y < 0 || x >= FBW || y >= FBH)
		return;
	p = (volatile u8*)(FBASE + (u32)y * FBSTRIDE + (u32)x * 4);
	p[0] = (rgb >> 16) & 0xff;	/* R */
	p[1] = (rgb >> 8) & 0xff;	/* G */
	p[2] = rgb & 0xff;		/* B */
	p[3] = 0xff;
}

static void
fbfill(int x0, int y0, int w, int h, u32 rgb)
{
	int x, y;

	for(y = y0; y < y0 + h; y++)
		for(x = x0; x < x0 + w; x++)
			fbpix(x, y, rgb);
}

void
fbputc(int c)
{
	int i, b;

	if(c == '\n'){
		fbx = 0;
		fby += Fbrows;
		if(fby + Fbrows > FBH)
			fby = 0;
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
			fby = 0;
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

void
fbinit(void)
{
	static u32 bars[] = {
		0xffffff, 0xffff00, 0x00ffff, 0x00ff00,
		0xff00ff, 0xff0000, 0x0000ff, 0x000000,
	};
	int i;

	/* A flat dark background, then eight bars across the top: if the
	 * bars appear, the framebuffer address/stride/format are right. */
	fbfill(0, 0, FBW, FBH, 0x101010);
	for(i = 0; i < 8; i++)
		fbfill(i * (FBW / 8), 0, FBW / 8, 48, bars[i]);
	fbx = 8;
	fby = 72;
}
