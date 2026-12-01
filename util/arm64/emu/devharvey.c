/*
 * #U - the Harvey host file system, as a device in the Dis runner's own
 * namespace.  This is the runner's equivalent of Inferno's #U on a Unix
 * host: every operation goes through Harvey's libc, so the VM sees the
 * namespace of the process it runs in and the kernel keeps enforcing
 * permissions.  What sits above it (mounts, binds, devmnt, devsrv) is
 * then Inferno's own namespace code, unchanged.
 *
 * The chan's host path is the chan's Cname chain, as in devfs-posix: the
 * qid comes from the host's Dir, so walk/stat see the real file identity
 * without the device keeping a side table.
 */
#include "dat.h"
#include "fns.h"
#include "error.h"

enum
{
	MAXPATH = 1024,
};

typedef struct Fs Fs;
struct Fs
{
	Cname	*name;		/* host path of this chan */
	int	fd;		/* open host descriptor, -1 if not open */
	Qid	rootqid;
};

#define FS(c)	((Fs*)(c)->aux)

extern void	k9_libcfree(void*);	/* libc's free */

static void	fsremove(Chan*);	/* ORCLOSE: close removes the file */

static char Errmsg[ERRMAX];

/* turn Harvey's %r into an Inferno error */
static void
fserror(void)
{
	rerrstr(Errmsg, sizeof Errmsg);
	error(Errmsg);
}

static void
fsfree(Chan *c)
{
	if(c->aux != nil){
		if(FS(c)->fd >= 0)
			close(FS(c)->fd);
		cnameclose(FS(c)->name);
		free(FS(c));
		c->aux = nil;
	}
}

static void
setqid(Chan *c, Dir *d)
{
	c->qid = d->qid;
	if(d->mode & DMDIR)
		c->qid.type |= QTDIR;
	else
		c->qid.type &= ~QTDIR;
}

static Chan*
fsattach(char *spec)
{
	Chan *c;
	Dir *d;

	if(!emptystr(spec) && strcmp(spec, "*") != 0)
		error(Ebadspec);
	if((d = dirstat("/")) == nil)
		fserror();
	if((d->mode & DMDIR) == 0){
		k9_libcfree(d);
		error(Enotdir);
	}

	c = devattach('U', spec);
	c->aux = smalloc(sizeof(Fs));
	FS(c)->name = newcname("/");
	FS(c)->fd = -1;
	setqid(c, d);
	c->qid.type = QTDIR;
	FS(c)->rootqid = c->qid;
	k9_libcfree(d);
	return c;
}

static Walkqid*
fswalk(Chan *c, Chan *nc, char **name, int nname)
{
	Walkqid *wq;
	Cname *current, *next;
	Dir *d;
	int j, alloc;
	volatile int ok;

	if(nname > 0)
		isdir(c);

	alloc = 0;
	wq = smalloc(sizeof(Walkqid)+(nname-1)*sizeof(Qid));
	current = nil;
	ok = 0;
	if(waserror()){
		if(ok && alloc && wq->clone != nil)
			cclose(wq->clone);
		if(ok)
			cnameclose(current);
		free(wq);
		return nil;
	}
	if(nc == nil){
		nc = devclone(c);
		nc->type = 0;
		alloc = 1;
	}
	wq->clone = nc;
	ok = 1;
	current = FS(c)->name;
	incref(&current->r);

	for(j = 0; j < nname; j++){
		if(!(nc->qid.type & QTDIR)){
			if(j == 0)
				error(Enotdir);
			break;
		}
		if(strcmp(name[j], ".") == 0 ||
		   (isdotdot(name[j]) &&
		    nc->qid.path == FS(c)->rootqid.path &&
		    nc->qid.type == FS(c)->rootqid.type)){
			wq->qid[wq->nqid++] = nc->qid;
			continue;
		}
		/*
		 * Copy on write: addelem frees its argument's extra
		 * reference when it has to copy, so hold one first and
		 * never close the object it returns.
		 */
		next = current;
		incref(&next->r);
		next = addelem(current, name[j]);
		if((d = dirstat(next->s)) == nil){
			cnameclose(next);
			if(j == 0)
				fserror();
			strncpy(up->env->errstr, Enonexist, ERRMAX);
			break;
		}
		setqid(nc, d);
		k9_libcfree(d);
		cnameclose(current);
		current = next;
		wq->qid[wq->nqid++] = nc->qid;
	}
	poperror();
	ok = 0;

	if(wq->nqid < nname){
		cnameclose(current);
		if(alloc){
			/*
			 * devclone aliases aux with the parent's, so drop it
			 * before closing: fsfree would free the Fs of the
			 * chan we walked from.
			 */
			wq->clone->aux = nil;
			wq->clone->type = 0;
			cclose(wq->clone);
		}
		wq->clone = nil;
	}else if(wq->clone){
		nc->aux = smalloc(sizeof(Fs));
		nc->type = c->type;
		FS(nc)->name = current;
		FS(nc)->fd = -1;
		FS(nc)->rootqid = FS(c)->rootqid;
	}else
		cnameclose(current);
	return wq;
}

static int
fsstat(Chan *c, uchar *dp, int n)
{
	Dir *d;
	int r;

	if((d = dirstat(FS(c)->name->s)) == nil)
		fserror();
	r = convD2M(d, dp, n);
	k9_libcfree(d);
	return r;
}

static Chan*
fsopen(Chan *c, int mode)
{
	int fd;

	if(c->qid.type & QTDIR){
		/* the host descriptor is opened on the first read */
		c->mode = openmode(mode);
		c->flag |= COPEN;
		c->offset = 0;
		return c;
	}
	if(FS(c)->fd >= 0)
		return c;
	if((fd = open(FS(c)->name->s, mode | (mode & ORCLOSE))) < 0)
		fserror();
	FS(c)->fd = fd;
	c->mode = openmode(mode);
	c->flag |= COPEN;
	c->offset = 0;
	c->iounit = 0;
	return c;
}

static void
fsclose(Chan *c)
{
	if(c->aux == nil)
		return;
	/*
	 * ORCLOSE: the file is removed when the last descriptor for it is
	 * closed.  The kernel marks the chan when the open mode asked for
	 * it, so the removal belongs here, as it does in devenv and devsrv
	 * (and, for a 9P mount, in the server that sees Topen's mode).
	 * Close cannot fail, so a failed remove is ignored.
	 */
	if((c->flag & CRCLOSE) != 0 && !waserror()){
		fsremove(c);
		poperror();
	}
	fsfree(c);
}

static void
fscreate(Chan *c, char *name, int mode, ulong perm)
{
	Cname *n;
	Dir *d;
	int fd;

	n = addelem(FS(c)->name, name);
	if(waserror()){
		cnameclose(n);
		nexterror();
	}
	if((fd = create(n->s, mode, perm)) < 0)
		fserror();
	if((d = dirstat(n->s)) == nil){
		close(fd);
		fserror();
	}
	cnameclose(FS(c)->name);
	FS(c)->name = n;
	FS(c)->fd = fd;
	setqid(c, d);
	k9_libcfree(d);
	c->mode = openmode(mode);
	c->flag |= COPEN;
	c->offset = 0;
	poperror();
}

static long
fsdirread(Chan *c, void *va, long n, vlong off)
{
	Dir *d;
	int i, ne, r;
	long m;
	uchar *p;

	if(FS(c)->fd < 0){
		if((FS(c)->fd = open(FS(c)->name->s, OREAD)) < 0)
			fserror();
	}
	if(off != c->offset && seek(FS(c)->fd, off, 0) < 0)
		fserror();
	if((ne = dirread(FS(c)->fd, &d)) < 0)
		fserror();
	m = 0;
	p = va;
	for(i = 0; i < ne; i++){
		r = convD2M(&d[i], p + m, n - m);
		if(r <= BIT16SZ)
			break;
		m += r;
	}
	if(ne >= 0)
		k9_libcfree(d);
	return m;
}

static long
fsread(Chan *c, void *va, long n, vlong off)
{
	long r;

	if(c->qid.type & QTDIR)
		return fsdirread(c, va, n, off);
	if(FS(c)->fd < 0)
		error(Ebadusefd);
	/*
	 * Sequential reads use read(2), not pread(2): a stream such as a
	 * /net ctl file has no offsets, and pread on one either fails or
	 * waits for data that the offset forbids.  rread has already
	 * updated c->offset, so equal offsets mean "the next byte".
	 */
	if(off == c->offset)
		r = read(FS(c)->fd, va, n);
	else
		r = pread(FS(c)->fd, va, n, off);
	if(r < 0)
		fserror();
	return r;
}

static long
fswrite(Chan *c, void *va, long n, vlong off)
{
	long r;

	if(c->qid.type & QTDIR)
		error(Eisdir);
	if(FS(c)->fd < 0)
		error(Ebadusefd);
	if(off == c->offset)
		r = write(FS(c)->fd, va, n);
	else
		r = pwrite(FS(c)->fd, va, n, off);
	if(r < 0)
		fserror();
	return r;
}

static void
fsremove(Chan *c)
{
	if(FS(c)->fd >= 0){
		close(FS(c)->fd);
		FS(c)->fd = -1;
	}
	if(remove(FS(c)->name->s) < 0)
		fserror();
}

static int
fswstat(Chan *c, uchar *dp, int n)
{
	Dir d;
	char buf[MAXPATH];

	if(convM2D(dp, n, &d, buf) == 0)
		error(Ebadstat);
	if(FS(c)->fd >= 0){
		if(dirfwstat(FS(c)->fd, &d) < 0)
			fserror();
	}else if(dirwstat(FS(c)->name->s, &d) < 0)
		fserror();
	return n;
}

Dev fsdevtab = {
	'U',
	"harvey",

	devinit,
	fsattach,
	fswalk,
	fsstat,
	fsopen,
	fscreate,
	fsclose,
	fsread,
	devbread,
	fswrite,
	devbwrite,
	fsremove,
	fswstat,
};
