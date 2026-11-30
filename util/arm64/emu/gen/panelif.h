void Panel_close(void*);
typedef struct F_Panel_close F_Panel_close;
struct F_Panel_close
{
	WORD	regs[NREG-1];
	WORD	noret;
	uchar	temps[24];
};
void Panel_fill(void*);
typedef struct F_Panel_fill F_Panel_fill;
struct F_Panel_fill
{
	WORD	regs[NREG-1];
	WORD	noret;
	uchar	temps[24];
	Draw_Rect	r;
	WORD	c;
};
void Panel_flush(void*);
typedef struct F_Panel_flush F_Panel_flush;
struct F_Panel_flush
{
	WORD	regs[NREG-1];
	WORD	noret;
	uchar	temps[24];
	Draw_Rect	r;
};
void Panel_line(void*);
typedef struct F_Panel_line F_Panel_line;
struct F_Panel_line
{
	WORD	regs[NREG-1];
	WORD	noret;
	uchar	temps[24];
	Draw_Point	p0;
	Draw_Point	p1;
	WORD	c;
	WORD	width;
};
void Panel_open(void*);
typedef struct F_Panel_open F_Panel_open;
struct F_Panel_open
{
	WORD	regs[NREG-1];
	WORD*	ret;
	uchar	temps[24];
	WORD	w;
	WORD	h;
};
void Panel_rect(void*);
typedef struct F_Panel_rect F_Panel_rect;
struct F_Panel_rect
{
	WORD	regs[NREG-1];
	WORD	noret;
	uchar	temps[24];
	Draw_Rect	r;
	WORD	c;
	WORD	width;
};
void Panel_size(void*);
typedef struct F_Panel_size F_Panel_size;
struct F_Panel_size
{
	WORD	regs[NREG-1];
	struct{ WORD t0; WORD t1; }*	ret;
	uchar	temps[24];
};
void Panel_text(void*);
typedef struct F_Panel_text F_Panel_text;
struct F_Panel_text
{
	WORD	regs[NREG-1];
	WORD	noret;
	uchar	temps[24];
	Draw_Point	p;
	String*	s;
	WORD	style;
	WORD	c;
};
void Panel_textwidth(void*);
typedef struct F_Panel_textwidth F_Panel_textwidth;
struct F_Panel_textwidth
{
	WORD	regs[NREG-1];
	WORD*	ret;
	uchar	temps[24];
	String*	s;
	WORD	style;
};
#define Panel_PATH "$Panel"
