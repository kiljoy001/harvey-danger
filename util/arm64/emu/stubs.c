/*
 * The parts of the Inferno runtime that a headless Dis command does not
 * need yet: the host process API (spawn/pexit), the 9P namespace calls
 * libinterp still references, dynamic loading, crypto and libm.
 *
 * They exist so the runner links and runs simple modules; each is a
 * documented no-op rather than a surprise at link time.  Real
 * implementations arrive with Sys->spawn, dial and the crypto modules.
 */
#include "dat.h"
#include "fns.h"
#include "error.h"
#include "interp.h"
#include "kernel.h"

/* ---- errors ---- */

void
error(char *err)
{
	if(err != up->env->errstr && up->env->errstr != nil)
		kstrcpy(up->env->errstr, err, ERRMAX);
	nexterror();
}

void
errorf(char *fmt, ...)
{
	char buf[ERRMAX];
	va_list arg;

	va_start(arg, fmt);
	vseprint(buf, buf + sizeof buf, fmt, arg);
	va_end(arg);
	error(buf);
}

void
exhausted(char *resource)
{
	char buf[64];

	snprint(buf, sizeof buf, "out of %s", resource);
	error(buf);
}

void
panic(char *fmt, ...)
{
	char buf[256];
	va_list arg;

	va_start(arg, fmt);
	vseprint(buf, buf + sizeof buf, fmt, arg);
	va_end(arg);
	fprint(2, "disvm: panic: %s\n", buf);
	exits("panic");
}

/* ---- host process API ---- */

long
osmillisec(void)
{
	return (long)(nsec() / 1000000ULL);
}

vlong
osusectime(void)
{
	return (vlong)(nsec() / 1000ULL);
}

int
osmillisleep(ulong ms)
{
	if(ms > 0)
		sleep((int)ms);
	return 0;
}

void
osyield(void)
{
	sleep(0);
}

void
oslopri(void)
{
}

/*
 * Emu's threads are Harvey processes that share memory (rfork RFMEM):
 * the kernel gives each one a private copy of the stack at the same
 * address, so up (which lives in a stack variable, see disvm.c) is per
 * thread.
 *
 * A blocked VM thread waits on a user-level semaphore of its own
 * (semacquire/semrelease, which work between RFMEM processes) rather
 * than on a rendezvous.  A rendezvous can only pair two callers of the
 * same tag, so it cannot broadcast: when the last Dis prog exits,
 * cleanexit must wake *every* thread, including one that is waiting to
 * be handed the interpreter, or the process rc forked would stay alive
 * and the prompt would never come back.
 */
enum {
	Maxvmt = 64,
};

typedef struct Vmt Vmt;
struct Vmt {
	Proc	*p;
	i32	sem;
};

static Vmt	vmtab[Maxvmt];
static Lock	vmtlk;
static int	vmexiting;

static void	threadexit(void);

static Vmt*
vmtlookup(Proc *p)
{
	Vmt *t, *avail;
	int i;

	lock(&vmtlk);
	avail = nil;
	for(i = 0; i < Maxvmt; i++){
		t = &vmtab[i];
		if(t->p == p){
			unlock(&vmtlk);
			return t;
		}
		if(avail == nil && t->p == nil)
			avail = t;
	}
	if(avail == nil){
		unlock(&vmtlk);
		panic("disvm: more than %d VM threads", Maxvmt);
	}
	avail->p = p;
	unlock(&vmtlk);
	return avail;
}

void
osblock(void)
{
	Vmt *t;

	t = vmtlookup(up);
	semacquire(&t->sem, 1);
	if(vmexiting)
		threadexit();
}

void
osready(Proc *p)
{
	Vmt *t;

	if(p == nil)
		return;
	t = vmtlookup(p);
	semrelease(&t->sem, 1);
}

static void
threadexit(void)
{
	pexit(nil, 0);
}

void
oshostintr(Proc *p)
{
	USED(p);
}

void
oslongjmp(void *regs, osjmpbuf env, int val)
{
	USED(regs);
	longjmp(env, val);
}

/*
 * A kproc is one more Harvey process sharing this process's memory, so
 * the VM's scheduler can run on another stack while a syscall blocks.
 * The child gets the new Proc (and a private up, from disvm.c's stack
 * variable), then runs the requested entry point.
 */
void
kproc(char *name, void (*fn)(void *), void *arg, int flags)
{
	Proc *p;
	Pgrp *pg;
	Fgrp *fg;
	Egrp *eg;
	int pid;

	p = newproc();
	if(p == nil)
		panic("kproc: no memory");

	if(flags & KPDUPPG){
		pg = up->env->pgrp;
		incref(&pg->r);
		p->env->pgrp = pg;
	}
	if(flags & KPDUPFDG){
		fg = up->env->fgrp;
		incref(&fg->r);
		p->env->fgrp = fg;
	}
	if(flags & KPDUPENVG){
		eg = up->env->egrp;
		incref(&eg->r);
		p->env->egrp = eg;
	}
	p->env->uid = up->env->uid;
	p->env->gid = up->env->gid;
	kstrdup(&p->env->user, up->env->user);
	strncpy(p->text, name, sizeof p->text - 1);
	p->func = fn;
	p->arg = arg;

	pid = rfork(RFPROC|RFMEM|RFNOWAIT);
	if(pid < 0)
		return;
	if(pid == 0){
		up = p;
		up->pid = up->sigid = getpid();
		strncpy(up->text, name, sizeof up->text - 1);
		fn(arg);
		pexit(name, 0);
	}
}

void
pexit(char *msg, int freep)
{
	Proc *p;

	USED(freep);
	lock(&procs.l);
	p = up;
	if(p != nil){
		if(p->prev != nil)
			p->prev->next = p->next;
		else
			procs.head = p->next;
		if(p->next != nil)
			p->next->prev = p->prev;
		else
			procs.tail = p->prev;
	}
	unlock(&procs.l);
	_exits(msg != nil ? msg : "");
}

void
cleanexit(int x)
{
	Vmt *t;
	int i;

	USED(x);
	/*
	 * The VM has no progs left.  Wake every thread so each leaves
	 * through threadexit(): a kproc thread leaving ends only that
	 * Harvey process, but the process rc forked is one of them, and
	 * its exit is what brings the prompt back.
	 */
	lock(&vmtlk);
	vmexiting = 1;
	unlock(&vmtlk);
	for(i = 0; i < Maxvmt; i++){
		t = &vmtab[i];
		if(t->p != nil)
			semrelease(&t->sem, 1);
	}
	threadexit();
}

void
setid(char *name, int owner)
{
	USED(name);
	USED(owner);
}

int
kbind(char *name, char *old, int flag)
{
	USED(name);
	USED(old);
	USED(flag);
	return bind(name, old, flag);
}

/* ---- Inferno namespace bits libinterp still mentions ---- */

Chan *
namec(char *name, int how, int perm, ulong mode)
{
	USED(name); USED(how); USED(perm); USED(mode);
	error("inferno namespace not built");
	return nil;
}

void
cclose(Chan *c)
{
	USED(c);
}

Chan *
fdtochan(Fgrp *f, int fd, int mode, int chk, int x)
{
	USED(f); USED(fd); USED(mode); USED(chk); USED(x);
	error("inferno channels not built");
	return nil;
}

/* ---- dynamic loading (dlm-Plan9 without the kernel dynld) ---- */

void
newdyndata(Modlink *ml)
{
	USED(ml);
}

void
freedyndata(Modlink *ml)
{
	USED(ml);
}

Module *
newdyncode(int type, char *path, Dir *d)
{
	USED(type); USED(path); USED(d);
	return nil;
}

void
freedyncode(Module *m)
{
	USED(m);
}

/* The JIT is not built: no code is generated, so nothing to free or abort,
 * and the type table never reaches a compiler-side hook. */
void
freejitcode(void *p, ulong size)
{
	USED(p);
	USED(size);
}

void
compileabort(void)
{
}

void
freetypejit(Type *t)
{
	USED(t);
}

/* lib9's strdup, from the pool: see lib9.h.  The module loader stores
 * m->name with this and free()s it, so it must be emu memory. */
char*
emu_strdup(const char *s)
{
	char *p;
	usize n;

	n = strlen(s) + 1;
	p = malloc(n);
	if(p != nil)
		memmove(p, s, n);
	return p;
}

/* random.c seeds the Dis random module from this.  There is no /dev/urandom
 * underneath a Harvey user program, so it is seeded from the clock. */
void
prng(uchar *buf, int nbytes)
{
	static uvlong s;
	int i;

	if(s == 0)
		s = nsec() | 1;
	for(i = 0; i < nbytes; i++){
		s ^= s << 13;
		s ^= s >> 7;
		s ^= s << 17;
		buf[i] = s;
	}
}

int
prngtry(uchar *buf, int nbytes)
{
	prng(buf, nbytes);
	return 0;
}

int
dynldable(int type)
{
	USED(type);
	return 0;
}

int
compile(Module *m, int type, Modlink *ml)
{
	USED(m); USED(type); USED(ml);
	return -1;
}

/*
 * The builtin modules are registered from here: purgatorio generates this
 * function from its module list (libinterp/mkfile), and this host builds
 * only the ones it ports.  Without the call, every `load Sys` returns nil
 * and a module dies with "module not loaded".
 */
void
modinit(void)
{
	sysmodinit();
}

WORD
modstatus(REG *r, char *msg, int n)
{
	USED(r); USED(msg); USED(n);
	return 0;
}

/* ---- libm ---- */

double	__ieee754_acos(double x) { USED(x); return 0; }
double	__ieee754_acosh(double x) { USED(x); return 0; }
double	__ieee754_asin(double x) { USED(x); return 0; }
double	__ieee754_atanh(double x) { USED(x); return 0; }
double	__ieee754_atan2(double x, double y) { USED(x); USED(y); return 0; }
double	__ieee754_cosh(double x) { USED(x); return 0; }
double	__ieee754_exp(double x) { USED(x); return 0; }
double	__ieee754_fmod(double x, double y) { USED(x); USED(y); return 0; }
double	__ieee754_hypot(double x, double y) { USED(x); USED(y); return 0; }
double	__ieee754_j0(double x) { USED(x); return 0; }
double	__ieee754_j1(double x) { USED(x); return 0; }
double	__ieee754_jn(int n, double x) { USED(n); USED(x); return 0; }
double	__ieee754_lgamma_r(double x, int *s) { USED(x); if(s) *s = 1; return 0; }
double	__ieee754_log(double x) { USED(x); return 0; }
double	__ieee754_log10(double x) { USED(x); return 0; }
double	__ieee754_pow(double x, double y) { USED(x); USED(y); return 0; }
double	__ieee754_remainder(double x, double y) { USED(x); USED(y); return 0; }
double	__ieee754_sinh(double x) { USED(x); return 0; }
double	__ieee754_sqrt(double x) { USED(x); return 0; }
double	__ieee754_y0(double x) { USED(x); return 0; }
double	__ieee754_y1(double x) { USED(x); return 0; }
double	__ieee754_yn(int n, double x) { USED(n); USED(x); return 0; }
double	asinh(double x) { USED(x); return 0; }
double	cbrt(double x) { USED(x); return 0; }
double	copysign(double x, double y) { USED(x); USED(y); return 0; }
double	erf(double x) { USED(x); return 0; }
double	erfc(double x) { USED(x); return 0; }
double	expm1(double x) { USED(x); return 0; }
double	fdim(double x, double y) { USED(x); USED(y); return 0; }
double	finite(double x) { USED(x); return 1; }
double	fmax(double x, double y) { USED(x); USED(y); return 0; }
double	fmin(double x, double y) { USED(x); USED(y); return 0; }
int	gfltconv(Fmt *f) { USED(f); return 0; }
int	ilogb(double x) { USED(x); return 0; }
double	log1p(double x) { USED(x); return 0; }
double	nextafter(double x, double y) { USED(x); USED(y); return 0; }
double	rint(double x) { USED(x); return 0; }
double	scalbn(double x, int n) { USED(x); USED(n); return 0; }
double	ipow10(int n) { USED(n); return 1; }
double	dot(int n, double *x, double *y) { USED(n); USED(x); USED(y); return 0; }
void	gemm(int a, int b, int c, int d, int e, double f,
             double *g, int h, double *i, int j, double k, double *l, int m)
{
	USED(a); USED(b); USED(c); USED(d); USED(e); USED(f);
	USED(g); USED(h); USED(i); USED(j); USED(k); USED(l); USED(m);
}
double	norm1(int n, double *x) { USED(n); USED(x); return 0; }
double	norm2(int n, double *x) { USED(n); USED(x); return 0; }
int	iamax(int n, double *x) { USED(n); USED(x); return 0; }
ulong	FPcontrol(ulong set, ulong mask) { USED(set); USED(mask); return 0; }
ulong	FPstatus(ulong set, ulong mask) { USED(set); USED(mask); return 0; }
ulong	getFPstatus(void) { return 0; }
ulong	getFPcontrol(void) { return 0; }
char	*g_fmt(char *b, double x, int n) { USED(x); USED(n); if(b) b[0]=0; return b; }

void
nexterror(void)
{
	oslongjmp(nil, up->estack[--up->nerr], 1);
}

int
limbosleep(ulong ms)
{
	if(ms > 0)
		sleep((int)ms);
	return 0;
}

void
dbgexit(Prog *p, int n, char *msg)
{
	USED(p); USED(n); USED(msg);
	exits("dbgexit");
}

void	(*comvec)(void);

int
mustbesigned(char *path, uchar *sig, ulong nsig, Dir *d)
{
	USED(path); USED(sig); USED(nsig); USED(d);
	return 0;
}

int
verifysigner(uchar *msg, int nmsg, uchar *sig, ulong nsig)
{
	USED(msg); USED(nmsg); USED(sig); USED(nsig);
	return 0;
}

void
closesigs(Skeyset *s)
{
	USED(s);
}

int
export(int fd, char *dir, int auth, int flag)
{
	USED(fd); USED(dir); USED(auth); USED(flag);
	return -1;
}

int
srvf2c(char *dir, char *file, void *io)
{
	USED(dir); USED(file); USED(io);
	return -1;
}

Fgrp *
dupfgrp(Fgrp *f)
{
	USED(f);
	return nil;
}

void
pgrpcpy(Pgrp *to, Pgrp *from)
{
	USED(to); USED(from);
}

Chan *
cclone(Chan *c)
{
	USED(c);
	return nil;
}

Cname *
newcname(char *s)
{
	USED(s);
	return nil;
}

void
cnameclose(Cname *n)
{
	USED(n);
}

/* The Inferno namespace has no devices here. */
Dev	*devtab[] = { nil };

/* ---- crypto (Sys->dial/ssl and the crypt module need a real lib) ---- */

int	aesCBCencrypt(uchar *p, int n, uchar *k) { USED(p); USED(n); USED(k); return -1; }
int	aesCBCdecrypt(uchar *p, int n, uchar *k) { USED(p); USED(n); USED(k); return -1; }
int	bfCBCencrypt(uchar *p, int n, uchar *k) { USED(p); USED(n); USED(k); return -1; }
int	bfCBCdecrypt(uchar *p, int n, uchar *k) { USED(p); USED(n); USED(k); return -1; }
void	setupAESstate(void *s, uchar *k, int n) { USED(s); USED(k); USED(n); }
void	setupBFstate(void *s, uchar *k, int n) { USED(s); USED(k); USED(n); }
void	setupDESstate(void *s, uchar *k, int n) { USED(s); USED(k); USED(n); }
void	setupIDEAstate(void *s, uchar *k, uchar *iv) { USED(s); USED(k); USED(iv); }
void	setupRC4state(void *s, uchar *k, int n) { USED(s); USED(k); USED(n); }
void	rc4(void *s, uchar *p, int n) { USED(s); USED(p); USED(n); }
void	rc4skip(void *s, int n) { USED(s); USED(n); }
void	rc4back(void *s, int n) { USED(s); USED(n); }
void	md4(uchar *p, ulong n, uchar *d, uchar *s) { USED(p); USED(n); USED(d); USED(s); }
void	md5(uchar *p, ulong n, uchar *d, uchar *s) { USED(p); USED(n); USED(d); USED(s); }
void	sha1(uchar *p, ulong n, uchar *d, uchar *s) { USED(p); USED(n); USED(d); USED(s); }
void	sha224(uchar *p, ulong n, uchar *d, uchar *s) { USED(p); USED(n); USED(d); USED(s); }
void	sha256(uchar *p, ulong n, uchar *d, uchar *s) { USED(p); USED(n); USED(d); USED(s); }
void	sha384(uchar *p, ulong n, uchar *d, uchar *s) { USED(p); USED(n); USED(d); USED(s); }
void	sha512(uchar *p, ulong n, uchar *d, uchar *s) { USED(p); USED(n); USED(d); USED(s); }
void	hmac_md5(uchar *p, ulong n, uchar *k, ulong kn, uchar *d, uchar *s) { USED(p); USED(n); USED(k); USED(kn); USED(d); USED(s); }
void	hmac_sha1(uchar *p, ulong n, uchar *k, ulong kn, uchar *d, uchar *s) { USED(p); USED(n); USED(k); USED(kn); USED(d); USED(s); }
void	genrandom(uchar *p, int n) { USED(p); USED(n); }
