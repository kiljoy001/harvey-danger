/*
 * jsfs.c - the script stage of the browser pipeline.
 *
 * The current Harvey V8 build is d8 (an executable), not an embeddable
 * library, so jsfs runs the script through d8 and serves the result.  The
 * file protocol is the one an embedded isolate will use later:
 *
 *	S eval		write a script; it is executed in a fresh d8
 *	S result	output of the last script
 *	S console	same as result
 *	S gen		generation counter
 *	S ctl		write "clear"
 *
 * d8 is expected at /js/d8 (staged by the test runner with --tree).
 */

#include <u.h>
#include <libc.h>
#include <fcall.h>
#include <thread.h>
#include <9p.h>
#include "ringfs.h"

typedef struct Buf Buf;
struct Buf {
	char	*p;
	int	n;
	int	cap;
};

static QLock	jslk;
static Buf	result;
static ulong	gen;
static int	usevp98;	/* a vp98 job server is mounted at /n/vp98 */

static void
bufgrow(Buf *b, int need)
{
	int ncap;
	char *np;

	if(b->n + need <= b->cap)
		return;
	ncap = b->cap ? b->cap : 256;
	while(ncap < b->n + need)
		ncap *= 2;
	np = realloc(b->p, ncap);
	if(np == nil)
		sysfatal("jsfs: out of memory");
	b->p = np;
	b->cap = ncap;
}

static void
bufadd(Buf *b, void *p, int n)
{
	if(n <= 0)
		return;
	bufgrow(b, n);
	memmove(b->p + b->n, p, n);
	b->n += n;
}

static void
bufputs(Buf *b, char *s)
{
	bufadd(b, s, strlen(s));
}

static int
slurpfile(char *path, char **out)
{
	int fd, n, tot, cap;
	char *buf, *np;

	fd = open(path, OREAD);
	if(fd < 0)
		return -1;
	cap = 8192;
	tot = 0;
	buf = malloc(cap);
	if(buf == nil){
		close(fd);
		return -1;
	}
	for(;;){
		if(tot == cap){
			cap *= 2;
			np = realloc(buf, cap);
			if(np == nil){
				free(buf);
				close(fd);
				return -1;
			}
			buf = np;
		}
		n = read(fd, buf + tot, cap - tot);
		if(n < 0){
			free(buf);
			close(fd);
			return -1;
		}
		if(n == 0)
			break;
		tot += n;
	}
	close(fd);
	buf[tot] = 0;
	*out = buf;
	return tot;
}

static int
mkpath(char *path)
{
	char dir[128], *p;
	int fd;

	snprint(dir, sizeof dir, "%s", path);
	for(p = dir + 1; *p; p++){
		if(*p != '/')
			continue;
		*p = 0;
		fd = create(dir, OREAD, DMDIR|0777);
		if(fd >= 0)
			close(fd);
		*p = '/';
	}
	fd = create(path, OREAD, DMDIR|0777);
	if(fd >= 0){
		close(fd);
		return 0;
	}
	return -1;
}

/*
 * Run through a vp98 job server mounted at /n/vp98.  The job tree is the
 * interface: clone, write src, write ctl "run" (which returns when the
 * script and its timers are done), then read out/val/err.
 */
static int
jsrunvp98(char *code, char **out)
{
	char id[32], path[128], *res;
	int fd, n, nres;

	fd = open("/n/vp98/clone", OREAD);
	if(fd < 0)
		return -1;
	n = read(fd, id, sizeof id - 1);
	close(fd);
	if(n <= 0)
		return -1;
	id[n] = 0;
	while(n > 0 && (id[n-1] == '\n' || id[n-1] == ' '))
		id[--n] = 0;

	snprint(path, sizeof path, "/n/vp98/%s/src", id);
	fd = create(path, OWRITE|OTRUNC, 0600);
	if(fd < 0)
		return -1;
	n = write(fd, code, strlen(code));
	close(fd);
	if(n < 0)
		return -1;

	snprint(path, sizeof path, "/n/vp98/%s/ctl", id);
	fd = open(path, OWRITE);
	if(fd < 0)
		return -1;
	n = write(fd, "run", 3);
	close(fd);
	if(n != 3)
		return -1;

	/*
	 * "run" is synchronous for the writer; out, val and err are
	 * complete.  The console is print() output, falling back to the
	 * completion value and then to the exception text.
	 */
	nres = 0;
	res = nil;
	snprint(path, sizeof path, "/n/vp98/%s/out", id);
	n = slurpfile(path, &res);
	if(n > 0)
		nres = n;
	else{
		free(res);
		res = nil;
		snprint(path, sizeof path, "/n/vp98/%s/val", id);
		n = slurpfile(path, &res);
		if(n > 0)
			nres = n;
		else{
			free(res);
			res = nil;
			snprint(path, sizeof path, "/n/vp98/%s/err", id);
			n = slurpfile(path, &res);
			if(n > 0)
				nres = n;
		}
	}
	/* best effort: remove the job tree once the result is read */
	snprint(path, sizeof path, "/n/vp98/%s", id);
	remove(path);

	if(nres == 0){
		free(res);
		return 0;
	}
	*out = res;
	return nres;
}

static void
jsusevp98(void)
{
	char addr[128];
	int fd, n;

	if(access("/n/vp98/clone", AEXIST) == 0){
		usevp98 = 1;
		return;
	}
	fd = open("/js/vp98", OREAD);
	if(fd < 0)
		return;
	n = read(fd, addr, sizeof addr - 1);
	close(fd);
	if(n <= 0)
		return;
	addr[n] = 0;
	while(n > 0 && (addr[n-1] == '\n' || addr[n-1] == ' '))
		addr[--n] = 0;
	if(addr[0] == 0)
		return;
	mkpath("/n");
	mkpath("/n/vp98");
	if(ringmount(addr, "/n/vp98") < 0){
		print("jsfs: vp98 mount %s: %r\n", addr);
		return;
	}
	usevp98 = 1;
	print("jsfs: using vp98 at %s\n", addr);
}

static int
jsrun(char *code, char **out)
{
	int fd, n;
	Waitmsg *w;

	if(usevp98)
		return jsrunvp98(code, out);

	remove("/jsout");
	fd = create("/jsout", OWRITE|OTRUNC, 0666);
	if(fd < 0)
		return -1;
	switch(rfork(RFPROC|RFFDG)){
	case -1:
		close(fd);
		return -1;
	case 0:
		dup(fd, 1);
		dup(fd, 2);
		close(fd);
		execl("/js/d8", "d8", "-e", code, nil);
		exits("exec d8");
	}
	close(fd);
	while((w = wait()) != nil)
		free(w);
	n = slurpfile("/jsout", out);
	return n;
}
static void
jsread(Req *r)
{
	char *aux, buf[32];

	aux = r->fid->file->aux;
	if(strcmp(aux, "gen") == 0){
		qlock(&jslk);
		snprint(buf, sizeof buf, "%lud\n", gen);
		qunlock(&jslk);
		readbuf(r, buf, strlen(buf));
	} else if(strcmp(aux, "result") == 0 || strcmp(aux, "console") == 0){
		qlock(&jslk);
		readbuf(r, result.p, result.n);
		qunlock(&jslk);
	} else {
		respond(r, "bad file");
		return;
	}
	respond(r, nil);
}

static void
jswrite(Req *r)
{
	char *aux, *code, *out;
	int n;

	aux = r->fid->file->aux;
	if(strcmp(aux, "ctl") == 0){
		qlock(&jslk);
		result.n = 0;
		qunlock(&jslk);
		r->ofcall.count = r->ifcall.count;
		respond(r, nil);
		return;
	}
	if(strcmp(aux, "eval") != 0){
		respond(r, "read-only");
		return;
	}
	n = r->ifcall.count;
	code = malloc(n + 1);
	if(code == nil){
		respond(r, "out of memory");
		return;
	}
	memmove(code, r->ifcall.data, n);
	code[n] = 0;
	print("jsfs: eval start\n");
	out = nil;
	n = jsrun(code, &out);
	print("jsfs: eval done %d\n", n);
	qlock(&jslk);
	result.n = 0;
	if(n < 0)
		bufputs(&result, "jsfs: d8 exec failed\n");
	else
		bufadd(&result, out, n);
	gen++;
	qunlock(&jslk);
	free(code);
	free(out);
	r->ofcall.count = r->ifcall.count;
	respond(r, nil);
}

void
jsfsserve(int fd)
{
	Srv s;
	File *f;
	static struct {
		char	*name;
		u32	mode;
	} files[] = {
		{ "eval", 0666 }, { "result", 0444 }, { "console", 0444 },
		{ "gen", 0444 }, { "ctl", 0222 },
	};
	int i;

	jsusevp98();

	memset(&s, 0, sizeof s);
	s.tree = alloctree("browser", "browser", DMDIR|0555, nil);
	if(s.tree == nil)
		sysfatal("jsfs: alloctree: %r");
	for(i = 0; i < nelem(files); i++){
		f = createfile(s.tree->root, files[i].name, "browser",
			       files[i].mode, files[i].name);
		if(f == nil)
			sysfatal("jsfs: create %s: %r", files[i].name);
		closefile(f);
	}
	s.read = jsread;
	s.write = jswrite;
	s.infd = fd;
	s.outfd = fd;
	s.msize = 32768;
	s.threaded = 0;		/* runjs forks; keep it in this process */
	srv(&s);
}

void
jsfsserver(char *name)
{
	int fd;

	/* one client: serving in this process keeps runjs's fork/exec sane */
	fd = ringlisten(name);
	if(fd >= 0)
		jsfsserve(fd);
}
