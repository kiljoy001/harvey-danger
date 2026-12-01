void Tensor_act(void*);
typedef struct F_Tensor_act F_Tensor_act;
struct F_Tensor_act
{
	WORD	regs[NREG-1];
	WORD	noret;
	uchar	temps[24];
	Array*	in;
	Array*	out;
	WORD	act;
};
void Tensor_add(void*);
typedef struct F_Tensor_add F_Tensor_add;
struct F_Tensor_add
{
	WORD	regs[NREG-1];
	WORD	noret;
	uchar	temps[24];
	Array*	a;
	Array*	b;
	Array*	out;
};
void Tensor_conv(void*);
typedef struct F_Tensor_conv F_Tensor_conv;
struct F_Tensor_conv
{
	WORD	regs[NREG-1];
	WORD	noret;
	uchar	temps[24];
	Array*	in;
	WORD	c;
	WORD	h;
	WORD	w;
	Array*	wt;
	WORD	oc;
	WORD	kh;
	WORD	kw;
	WORD	stride;
	WORD	pad;
	WORD	group;
	Array*	bias;
	WORD	act;
	Array*	out;
};
void Tensor_fromhalf(void*);
typedef struct F_Tensor_fromhalf F_Tensor_fromhalf;
struct F_Tensor_fromhalf
{
	WORD	regs[NREG-1];
	WORD	noret;
	uchar	temps[24];
	Array*	h;
	Array*	out;
};
void Tensor_fromreal(void*);
typedef struct F_Tensor_fromreal F_Tensor_fromreal;
struct F_Tensor_fromreal
{
	WORD	regs[NREG-1];
	WORD	noret;
	uchar	temps[24];
	Array*	r;
	Array*	out;
};
void Tensor_kind(void*);
typedef struct F_Tensor_kind F_Tensor_kind;
struct F_Tensor_kind
{
	WORD	regs[NREG-1];
	String**	ret;
	uchar	temps[24];
};
void Tensor_letterbox(void*);
typedef struct F_Tensor_letterbox F_Tensor_letterbox;
struct F_Tensor_letterbox
{
	WORD	regs[NREG-1];
	WORD	noret;
	uchar	temps[24];
	Array*	pix;
	WORD	w;
	WORD	h;
	REAL	scale;
	WORD	fill;
	WORD	bgr;
	Array*	out;
	WORD	ow;
	WORD	oh;
};
void Tensor_letterboxi420(void*);
typedef struct F_Tensor_letterboxi420 F_Tensor_letterboxi420;
struct F_Tensor_letterboxi420
{
	WORD	regs[NREG-1];
	WORD	noret;
	uchar	temps[24];
	Array*	y;
	Array*	cb;
	Array*	cr;
	WORD	w;
	WORD	h;
	REAL	scale;
	WORD	fill;
	WORD	bgr;
	Array*	out;
	WORD	ow;
	WORD	oh;
};
void Tensor_maxpool(void*);
typedef struct F_Tensor_maxpool F_Tensor_maxpool;
struct F_Tensor_maxpool
{
	WORD	regs[NREG-1];
	WORD	noret;
	uchar	temps[24];
	Array*	in;
	WORD	c;
	WORD	h;
	WORD	w;
	WORD	k;
	WORD	stride;
	WORD	pad;
	Array*	out;
};
void Tensor_s2d(void*);
typedef struct F_Tensor_s2d F_Tensor_s2d;
struct F_Tensor_s2d
{
	WORD	regs[NREG-1];
	WORD	noret;
	uchar	temps[24];
	Array*	in;
	WORD	c;
	WORD	h;
	WORD	w;
	Array*	out;
};
void Tensor_tohalf(void*);
typedef struct F_Tensor_tohalf F_Tensor_tohalf;
struct F_Tensor_tohalf
{
	WORD	regs[NREG-1];
	WORD	noret;
	uchar	temps[24];
	Array*	t;
	Array*	out;
};
void Tensor_toreal(void*);
typedef struct F_Tensor_toreal F_Tensor_toreal;
struct F_Tensor_toreal
{
	WORD	regs[NREG-1];
	WORD	noret;
	uchar	temps[24];
	Array*	t;
	Array*	out;
};
void Tensor_up2(void*);
typedef struct F_Tensor_up2 F_Tensor_up2;
struct F_Tensor_up2
{
	WORD	regs[NREG-1];
	WORD	noret;
	uchar	temps[24];
	Array*	in;
	WORD	c;
	WORD	h;
	WORD	w;
	Array*	out;
};
#define Tensor_PATH "$Tensor"
#define Tensor_None 0
#define Tensor_Relu 1
#define Tensor_Sigmoid 2
#define Tensor_Silu 3
