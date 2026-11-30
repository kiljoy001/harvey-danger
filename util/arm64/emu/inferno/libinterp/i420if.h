void I420_rgb24(void*);
typedef struct F_I420_rgb24 F_I420_rgb24;
struct F_I420_rgb24
{
	WORD	regs[NREG-1];
	WORD	noret;
	uchar	temps[24];
	Array*	y;
	Array*	cb;
	Array*	cr;
	WORD	w;
	WORD	h;
	Array*	out;
};
#define I420_PATH "$I420"
