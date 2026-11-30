void Bayer_merge(void*);
typedef struct F_Bayer_merge F_Bayer_merge;
struct F_Bayer_merge
{
	WORD	regs[NREG-1];
	WORD	noret;
	uchar	temps[24];
	Array*	raw;
	WORD	rw;
	WORD	rh;
	WORD	scale;
	WORD	red;
	WORD	rot;
	Array*	lr;
	Array*	lg;
	Array*	lb;
	Array*	y;
	Array*	cb;
	Array*	cr;
	Array*	mean;
	WORD	clip;
};
void Bayer_ndvi(void*);
typedef struct F_Bayer_ndvi F_Bayer_ndvi;
struct F_Bayer_ndvi
{
	WORD	regs[NREG-1];
	WORD	noret;
	uchar	temps[24];
	Array*	raw;
	WORD	rw;
	WORD	rh;
	WORD	scale;
	WORD	red;
	WORD	rot;
	WORD	nir;
	WORD	vis;
	WORD	black;
	WORD	floor;
	Array*	out;
	Array*	stat;
};
void Bayer_shade(void*);
typedef struct F_Bayer_shade F_Bayer_shade;
struct F_Bayer_shade
{
	WORD	regs[NREG-1];
	WORD	noret;
	uchar	temps[24];
	Array*	raw;
	WORD	rw;
	WORD	rh;
	WORD	black;
	WORD	max;
	Array*	table;
	WORD	gw;
	WORD	gh;
};
#define Bayer_PATH "$Bayer"
