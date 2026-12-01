/*
 * This file is part of the UCB release of Plan 9. It is subject to the license
 * terms in the LICENSE file found in the top-level directory of this
 * distribution and at http://akaros.cs.berkeley.edu/files/Plan9License. No
 * part of the UCB release of Plan 9, including this file, may be copied,
 * modified, propagated, or distributed except according to the terms contained
 * in the LICENSE file.
 */

#include "u.h"
#include "../port/lib.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"
#include "../port/error.h"

#define RAM_MAGIC 0xbedabb1e
#define Einvalid "Invalid ram file"
#define NBLOCK 4096	/* initial block map growth */

struct RamFile {
	unsigned int magic;
	char *n;
	struct RamFile *parent;
	struct RamFile *sibling;
	u64 length;
	u64 alloclength;
	int perm;
	int opencount;
	int deleteonclose;
	/*
	 * Blocks are allocated on demand.  The map starts at NBLOCK slots
	 * (32M of file) and doubles as needed: a compiler binary is much
	 * larger than the old fixed 32M ceiling, and a fixed array that big
	 * would cost every file 256K of pointers.
	 */
	void **blocks;
	u32 nblocks;
	union {
		struct RamFile *firstchild;
	};
};

static struct RamFile *ramroot;
static QLock ramlock;
static int devramdebug;

static void
printramfile(int offset, struct RamFile *file)
{
	int i;
	for(i = 0; i < offset; i++){
		print(" ");
	}
	print("ramfile: %x, magic:%x, name: %s, parent: %x, sibling:%x, length:%d, alloclength: %d, perm: %o\n",
	      file, file->magic, file->n, file->parent, file->sibling, file->length, file->alloclength, file->perm);
}

static void
debugwalkinternal(int offset, struct RamFile *current)
{
	printramfile(offset, current);
	for(current = current->firstchild; current != nil; current = current->sibling){
		if(current->perm & DMDIR){
			debugwalkinternal(offset + 1, current);
		} else {
			printramfile(offset, current);
		}
	}
}

static void
debugwalk()
{
	print("***********************\n");
	debugwalkinternal(0, ramroot);
}

static void
raminit(void)
{
	ramroot = (struct RamFile *)malloc(sizeof(struct RamFile));
	if(ramroot == nil){
		error("raminit: out of memory");
	}
	memset(ramroot, 0, sizeof(*ramroot));
	ramroot->n = smalloc(2);
	kstrdup(&ramroot->n, ".");
	ramroot->magic = RAM_MAGIC;
	ramroot->length = 0;
	ramroot->alloclength = 0;
	ramroot->perm = DMDIR | 0777;
	ramroot->firstchild = nil;
}

static void
ramreset(void)
{
}

static Chan *
ramattach(char *spec)
{
	Chan *c;
	char *buf;

	c = newchan();
	mkqid(&c->qid, (i64)ramroot, 0, QTDIR);
	c->dev = devtabget('@', 0);
	if(spec == nil)
		spec = "";
	buf = malloc(1 + UTFmax + strlen(spec) + 1);
	if(buf == nil){
		error("ramattach:out of memory");
	}
	sprint(buf, "#@%s", spec);
	c->path = newpath(buf);
	c->mode = 0777;
	free(buf);
	return c;
}

static int
ramgen(Chan *c, char *name, Dirtab *tab, int ntab, int pos, Dir *dp)
{
	Qid qid;
	int i;

	struct RamFile *current = (struct RamFile *)c->qid.path;
	if(pos == DEVDOTDOT){
		if(current->parent == nil){
			mkqid(&qid, (usize)current, 0, QTDIR);
			devdir(c, qid, "#@", 0, eve, current->perm, dp);
			return 1;
		} else {
			mkqid(&qid, (usize)current->parent, 0, QTDIR);
			devdir(c, qid, current->n, 0, eve, current->perm, dp);
			return 1;
		}
	}
	if(current->perm & DMDIR){
		current = current->firstchild;
		if(current == nil){
			return -1;
		}
	}
	for(i = 0; i < pos; i++){
		current = current->sibling;
		if(current == nil){
			return -1;
		}
	}
	mkqid(&qid, (usize)current, 0, current->perm & DMDIR ? QTDIR : 0);
	devdir(c, qid, current->n, current->length, eve, current->perm, dp);
	if(name == nil || strcmp(current->n, name) == 0){
		return 1;
	} else {
		return 0;
	}
}

static Walkqid *
ramwalk(Chan *c, Chan *nc, char **name, int nname)
{
	Proc *up = externup();
	qlock(&ramlock);
	if(waserror()){
		qunlock(&ramlock);
		nexterror();
	}
	Walkqid *wqid = devwalk(c, nc, name, nname, 0, 0, ramgen);
	poperror();
	qunlock(&ramlock);
	return wqid;
}

static i32
ramstat(Chan *c, u8 *dp, i32 n)
{
	Proc *up = externup();
	Dir dir;
	Qid qid;
	struct RamFile *current = (struct RamFile *)c->qid.path;

	if(current->magic != RAM_MAGIC)
		error("ramstat: current->magic != RAM_MAGIC");

	qlock(&ramlock);
	if(waserror()){
		qunlock(&ramlock);
		nexterror();
	}

	mkqid(&qid, c->qid.path, 0, current->perm & DMDIR ? QTDIR : 0);
	devdir(c, qid, current->n, current->length, eve, current->perm, &dir);

	i32 ret = convD2M(&dir, dp, n);
	poperror();
	qunlock(&ramlock);
	return ret;
}

static i32
ramwstat(Chan *c, u8 *dp, i32 n)
{
	Proc *up = externup();
	Dir d;
	struct RamFile *current = (struct RamFile *)c->qid.path;
	char *strs;

	if(current->magic != RAM_MAGIC)
		error("ramwstat:current->magic != RAM_MAGIC");

	qlock(&ramlock);
	if(waserror()){
		qunlock(&ramlock);
		nexterror();
	}

	strs = smalloc(n);
	n = convM2D(dp, n, &d, strs);
	if(n == 0)
		error(Eshortstat);
	if(d.mode != (u32)~0UL)
		current->perm = d.mode;
	if(d.uid && *d.uid)
		error(Eperm);
	if(d.name && *d.name && strcmp(current->n, d.name) != 0){
		if(strchr(d.name, '/') != nil)
			error(Ebadchar);
		// Invalid names should have been caught in convM2D()
		kstrdup(&current->n, d.name);
	}

	qunlock(&ramlock);
	free(strs);
	poperror();
	return n;
}

static Chan *
ramopen(Chan *c, int omode)
{
	Proc *up = externup();
	qlock(&ramlock);
	if(waserror()){
		qunlock(&ramlock);
		nexterror();
	}
	Chan *ret = devopen(c, omode, nil, 0, ramgen);
	struct RamFile *file = (struct RamFile *)c->qid.path;
	if(file->magic != RAM_MAGIC)
		error("ramopen:file->magic != RAM_MAGIC");
	/*
	 * ORCLOSE: the file is removed when the last descriptor for it is
	 * closed, as open(2) says.  close does the deletion.
	 */
	if(omode & ORCLOSE)
		file->deleteonclose = 1;
	qunlock(&ramlock);
	poperror();
	return ret;
}

static void delete(struct RamFile *file)
{
	Proc *up = externup();
	struct RamFile *prev = file->parent->firstchild;

	qlock(&ramlock);
	if(waserror()){
		qunlock(&ramlock);
		nexterror();
	}
	if(prev == file){
		// This is the first file - make any sibling the first child
		file->parent->firstchild = file->sibling;
	} else {
		// Find previous file
		for(; prev != nil && prev->sibling != file; prev = prev->sibling)
			;
		if(prev == nil){
			error("delete:previous of this file is nil?");
		} else {
			prev->sibling = file->sibling;
		}
	}
	if(!(file->perm & DMDIR)){
		for(u32 i = 0; i < file->nblocks; i++)
			free(file->blocks[i]);
		free(file->blocks);
	}
	file->magic = 0;
	free(file->n);
	free(file);
	if(devramdebug)
		debugwalk();
	poperror();
	qunlock(&ramlock);
}

static void
ramclose(Chan *c)
{
	struct RamFile *file = (struct RamFile *)c->qid.path;
	if(file->magic != RAM_MAGIC)
		error("close:file->magic != RAM_MAGIC");
	if(file->deleteonclose){
		delete(file);
	}
}

static i32
ramreadblock(Chan *c, void *buf, i32 n, i64 off)
{
	Proc *up = externup();
	// first block, last block
	int fb = off >> 13, fl = (off + n) >> 13, offinblock = off & 0x1fff;

	/*
	 * Files are read one 8K block at a time.  Directories are not a byte
	 * stream: their offset is a cookie and the entries are parsed from
	 * the whole buffer, so leave the request alone.
	 */
	if((c->qid.type & QTDIR) == 0 && fl != fb){
		n = 8192 - (off & 0x1fff);
		if(n < 0)
			return 0;
	}

	/* Directories use off as a cookie; only files have blocks. */
	if(!(c->qid.type & QTDIR) &&
	   (u32)fb >= ((struct RamFile *)c->qid.path)->nblocks)
		return 0;

	qlock(&ramlock);
	if(waserror()){
		qunlock(&ramlock);
		nexterror();
	}

	if(c->qid.type == QTDIR){
		i32 len = devdirread(c, buf, n, nil, 0, ramgen);
		poperror();
		qunlock(&ramlock);
		return len;
	}
	// Read file
	struct RamFile *file = (void *)c->qid.path;

	if(off + n > file->length)
		n = file->length - off;

	if(file->magic != RAM_MAGIC)
		error("ramreadblock:file->magic != RAM_MAGIC");
	if(n > 0 && off < file->length && file->blocks[fb])
		memmove(buf, file->blocks[fb] + offinblock, n);
	else
		n = 0;
	poperror();
	qunlock(&ramlock);
	return n;
}

static i32
ramread(Chan *c, void *v, i32 n, i64 off)
{
	i32 total = 0, amt;

	while(total < n){
		amt = ramreadblock(c, v + total, n - total, off + total);
		if(amt <= 0)
			break;
		total += amt;
		/*
		 * A directory read returns a batch of entries, not a byte
		 * stream: the next entry often does not fit in what is left
		 * of the buffer and devdirread then reports a short count.
		 * Retrying with the remainder makes it raise Eshort instead
		 * of returning the entries already produced.
		 */
		if(c->qid.type & QTDIR)
			break;
	}
	return total;
}

typedef double Align;
typedef union Header Header;

union Header {
	struct {
		Header *next;
		u32 size;
	} s;
	Align al;
};

static i32
ramwriteblock(Chan *c, void *v, i32 n, i64 off)
{
	Proc *up = externup();
	struct RamFile *file = (void *)c->qid.path;
	// first block, last block
	int fb = off >> 13, fl = (off + n) >> 13, offinblock = off & 0x1fff;

	// we only write one block.
	if(fl != fb){
		n = 8192 - (off & 0x1fff);
	}

	qlock(&ramlock);
	if(waserror()){
		qunlock(&ramlock);
		nexterror();
	}
	if(file->magic != RAM_MAGIC)
		error("ramwriteblock:file->magic != RAM_MAGIC");
	if((u32)fb >= file->nblocks){
		u32 want = file->nblocks ? file->nblocks : NBLOCK;
		void **nb;

		while(want <= (u32)fb){
			if(want > 0x40000)
				error("ramwriteblock:file too large");
			want *= 2;
		}
		nb = mallocz(want * sizeof(void *), 1);
		if(nb == nil)
			error("ramwriteblock:enomem");
		if(file->blocks != nil){
			memmove(nb, file->blocks,
			    file->nblocks * sizeof(void *));
			free(file->blocks);
		}
		file->blocks = nb;
		file->nblocks = want;
	}
	if(devramdebug)
		print("ramwrite: v %p n %#x off %#llx\n", v, n, off);
	if(!file->blocks[fb]){
		file->blocks[fb] = mallocz(8192, 1);
		if(!file->blocks[fb])
			error("ramwriteblock:enomem");
	}
	if(devramdebug){
		print("length of start of write=%do\n", offinblock);
	}
	memmove(file->blocks[fb] + offinblock, v, n);
	if((off + n) > file->length)
		file->length = off + n;
	poperror();
	qunlock(&ramlock);
	return n;
}

static i32
ramwrite(Chan *c, void *v, i32 n, i64 off)
{
	i32 total = 0, amt;

	if(devramdebug)
		print("Write %#x %#x %#x \n", v + total, n - total, off + total);
	while(total < n){
		if(devramdebug)
			print("Write block %#x %#x %#x total is %#x\n", v + total, n - total, off + total, total);
		amt = ramwriteblock(c, v + total, n - total, off + total);
		if(devramdebug)
			print("amt %#x\n", amt);
		if(amt <= 0)
			break;
		total += amt;
	}
	if(devramdebug)
		print("ramwrite %#x\n", total);
	return total;
}

void
ramcreate(Chan *c, char *name, int omode, int perm)
{
	Proc *up = externup();

	if(c->qid.type != QTDIR)
		error("ramcreate:not a directory");

	struct RamFile *parent = (struct RamFile *)c->qid.path;
	if(parent->magic != RAM_MAGIC)
		error("ramcreate:parent->magic != RAM_MAGIC");

	int orclose = omode & ORCLOSE;

	omode = openmode(omode);
	struct RamFile *file = (struct RamFile *)malloc(sizeof(struct RamFile));
	if(file == nil){
		error("ramcreate:no memory to create file struct");
	}
	memset(file, 0, sizeof(*file));
	file->length = 0;
	file->magic = RAM_MAGIC;
	file->n = smalloc(strlen(name) + 1);
	kstrdup(&file->n, name);
	file->perm = perm;
	file->parent = parent;
	if(orclose)
		file->deleteonclose = 1;	/* ORCLOSE: close removes it */

	qlock(&ramlock);
	if(waserror()){
		free(file->n);
		free(file);
		qunlock(&ramlock);
		nexterror();
	}

	file->sibling = parent->firstchild;
	parent->firstchild = file;
	mkqid(&c->qid, (usize)file, 0, file->perm & DMDIR ? QTDIR : 0);

	c->offset = 0;
	c->mode = omode;
	c->flag |= COPEN;
	qunlock(&ramlock);

	poperror();
}

void
ramshutdown(void)
{
}

void
ramremove(Chan *c)
{
	struct RamFile *doomed = (struct RamFile *)c->qid.path;
	if(doomed->magic != RAM_MAGIC)
		error("ramremove:file->magic != RAM_MAGIC");
	/*
	 * Delete now if nobody has it open; otherwise close does it.  Set
	 * the flag first: deleting frees the file.
	 */
	doomed->deleteonclose = 1;
	if(doomed->opencount == 0)
		delete(doomed);
}

Dev ramdevtab = {
	.dc = '@',
	.name = "ram",

	.reset = ramreset,
	.init = raminit,
	.shutdown = ramshutdown,
	.attach = ramattach,
	.walk = ramwalk,
	.stat = ramstat,
	.open = ramopen,
	.create = ramcreate,
	.close = ramclose,
	.read = ramread,
	.bread = devbread,
	.write = ramwrite,
	.bwrite = devbwrite,
	.remove = ramremove,
	.wstat = ramwstat,
};
