/*
 * disvm - run a Dis module on Harvey.
 *
 * One Harvey process hosts the Inferno VM (libinterp) and Inferno's own
 * namespace: chan.c, devmnt, devsrv and the devices are emu's, with the
 * host file system behind #U (devharvey.c).  A Dis program therefore
 * mounts and exports 9P like any emu, instead of borrowing the kernel's
 * mount table.
 *
 * There is one VM and one thread.  The emu normally runs the scheduler on
 * a thread of its own (kproc("dis", vmachine, ...) from release()), and
 * this host drops that request instead of re-entering the VM on the same
 * stack (see kproc in stubs.c).  The cost is that a blocking syscall -- a
 * sleep, a read on a pipe with no writer -- blocks the only VM: a program
 * that sleeps stalls the whole module rather than yielding to another Dis
 * process.  Real concurrency needs a thread-backed kproc and a per-thread
 * up.
 *
 *	disvm /dis/hello.dis
 *	disvm -m tcp!192.168.2.2!5650:/dis /dis/test20.dis
 */
#include "dat.h"
#include "fns.h"
#include "error.h"
#include "interp.h"

#undef	mallocz

/* from the linker script: the image base, which refs are offsets from */
extern	char	disvmbase[];

/* emu globals that its runtime expects (usually defined in emu/port/main.c) */
Procs	procs;
char	*eve;
char	*hosttype;
char	*cputype;
int	dflag;
int	vflag;
int	bflag = 1;
int	sflag;
int	qflag;
int	Xsize = 640;
int	Ysize = 480;
ulong	displaychan;
char	*tkfont;
int	tkstylus;
int	xtblbit;

Proc	**Xup;

static int
opencons(void)
{
	int n;

	n = open("/dev/cons", OREAD);
	if(n < 0)
		return -1;
	dup(n, 0);
	close(n);
	n = open("/dev/cons", OWRITE);
	if(n < 0)
		return -1;
	dup(n, 1);
	dup(n, 2);
	close(n);
	return 0;
}

/*
 *	-m addr:mnt
 *
 * Mount a 9P server in the VM's own namespace before the module is
 * loaded, the way emu mounts its root file system.  The address is what
 * dial(2) takes (tcp!host!port); the mount point is the text after the
 * last colon.  This is how /dis can come from a host server without the
 * kernel's mount: the runner dials, mounts and resolves /dis itself.
 */
static void
mountat(char *spec)
{
	char *mnt, *addr, netdir[128];
	int fd;

	mnt = strrchr(spec, ':');
	if(mnt == nil || mnt == spec || mnt[1] == 0)
		panic("bad -m %s: want addr:mnt", spec);
	*mnt++ = 0;
	addr = spec;

	fd = kdial(addr, nil, netdir, nil);
	if(fd < 0)
		panic("mount %s: dial: %r", addr);
	if(kmount(fd, -1, mnt, MREPL, "") < 0)
		panic("mount %s on %s: %r", addr, mnt);
	kclose(fd);
}

/* The VM's namespace: #U (the host file system) is the root, so every
 * path the module uses resolves through the process's own namespace
 * until something is mounted over it. */
static void
setroot(Osenv *e)
{
	chandevinit();

	if(waserror())
		panic("setting root: %r");
	e->pgrp->slash = namec("#U", Atodir, 0, 0);
	cnameclose(e->pgrp->slash->name);
	e->pgrp->slash->name = newcname("/");
	e->pgrp->dot = cclone(e->pgrp->slash);
	poperror();

	/* console as Inferno fds 0, 1 and 2, through the namespace */
	if(kopen("/dev/cons", OREAD) != 0)
		fprint(2, "disvm: cannot open /dev/cons: %r\n");
	kopen("/dev/cons", OWRITE);
	kopen("/dev/cons", OWRITE);
}

void
main(int argc, char **argv)
{
	Proc *p;
	Proc *upstore;	/* on the stack: an RFMEM thread gets its own copy */
	Osenv *e;
	int i;

	Xup = &upstore;

	/*
	 * Refs are offsets from the image base (see interp.h), so the
	 * runner may be linked anywhere in the user address space.
	 */
	refbase = (uchar*)disvmbase;

	p = newproc();
	if(p == nil)
		exits("no proc");
	/* newproc() owns the Osenv (embedded defenv); do not replace it,
	 * the VM frees it with its own allocator later. */
	e = p->env;
	e->fgrp = newfgrp(nil);
	e->pgrp = newpgrp();
	e->egrp = newegrp();
	if(e->fgrp == nil || e->pgrp == nil || e->egrp == nil)
		exits("no fd group");
	up = p;
	up->pid = up->sigid = getpid();
	strncpy(up->text, "disvm", sizeof up->text - 1);

	/* libc console for diagnostics; the module's fds come with setroot */
	if(opencons() < 0)
		fprint(2, "disvm: no console: %r\n");

	setroot(e);

	/* %q, so that error strings quoted by the runtime (%q%) print */
	quotefmtinstall();

	/* Register the $Sys builtins: in emu this is main()'s job
	 * (emu/Linux/emu.c), and disinit() does not do it. */
	sysmodinit();

	i = 1;
	while(i < argc && strcmp(argv[i], "-m") == 0){
		if(i+1 >= argc)
			break;
		mountat(argv[i+1]);
		i += 2;
	}
	if(i >= argc || argv[i][0] == 0){
		fprint(2, "usage: disvm [-m addr:mnt]... file.dis [args...]\n");
		exits("usage");
	}

	/* disinit: load, link, schedule and run the module */
	disinit(argv[i]);
	exits(nil);
}
