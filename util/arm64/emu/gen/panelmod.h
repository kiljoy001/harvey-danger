typedef struct{char *name; long sig; void (*fn)(void*); int size; int np; uchar map[16];} Runtab;
Runtab Panelmodtab[]={
	"close",0x9cd71c5e,Panel_close,32,0,{0},
	"fill",0x7d7b618b,Panel_fill,56,0,{0},
	"flush",0x51266ac4,Panel_flush,48,0,{0},
	"line",0xbc6d9839,Panel_line,56,0,{0},
	"open",0x6584767b,Panel_open,40,0,{0},
	"rect",0xfb1d4bdd,Panel_rect,56,0,{0},
	"size",0xf13fa6be,Panel_size,32,0,{0},
	"text",0x9c15b81c,Panel_text,56,2,{0x0,0x20,},
	"textwidth",0xbb323c87,Panel_textwidth,40,2,{0x0,0x80,},
	0
};
#define Panelmodlen	9
