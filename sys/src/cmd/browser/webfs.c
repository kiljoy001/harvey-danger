/*
 * webfs.c - the network stage of the browser pipeline.
 *
 * This is the plain-HTTP first cut: write a URL to `url`, the stage fetches
 * it over a TCP connection (dial uses cs for names, the identity
 * translation for numeric addresses) and serves the response body on
 * `src`.  `status` carries the response code or the error.  TLS,
 * redirects and cookies are deliberately left to the full webfs server;
 * htmlfs only needs the body and it takes that from `src` exactly as the
 * controller writes it today.
 *
 * A remote consumer reaches this stage through ringfs (il!host!port) and
 * htmlfs mounts the same way.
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

static QLock	weblock;
static Buf	body;
static char	status[128];
static ulong	gen;

static void
bufgrow(Buf *b, int need)
{
	int ncap;
	char *np;

	if(b->n + need <= b->cap)
		return;
	ncap = b->cap ? b->cap : 4096;
	while(ncap < b->n + need)
		ncap *= 2;
	np = realloc(b->p, ncap);
	if(np == nil)
		sysfatal("webfs: out of memory");
	b->p = np;
	b->cap = ncap;
}

static void
bufadd(Buf *b, char *p, int n)
{
	bufgrow(b, n);
	memmove(b->p + b->n, p, n);
	b->n += n;
}

static int
parseurl(char *url, char *host, int hlen, char *port, int plen,
    char *path, int pathlen)
{
	char *p, *slash, *colon;
	int n;

	if(strncmp(url, "http://", 7) != 0){
		snprint(status, sizeof status, "error: only http:// is supported");
		return -1;
	}
	p = url + 7;
	slash = strchr(p, '/');
	n = slash ? slash - p : strlen(p);
	if(n <= 0 || n >= hlen){
		snprint(status, sizeof status, "error: bad host");
		return -1;
	}
	memmove(host, p, n);
	host[n] = 0;
	snprint(port, plen, "80");
	colon = strrchr(host, ':');
	if(colon != nil){
		*colon++ = 0;
		snprint(port, plen, "%s", colon);
	}
	snprint(path, pathlen, "%s", slash ? slash : "/");
	return 0;
}

static void
fetch(char *url)
{
	char host[128], port[16], path[512], req[1024], buf[8192];
	char *hdr, *end;
	int fd, cfd, n, code;
	Buf raw;

	qlock(&weblock);
	body.n = 0;
	status[0] = 0;
	gen++;
	qunlock(&weblock);

	if(parseurl(url, host, sizeof host, port, sizeof port,
	    path, sizeof path) < 0)
		return;

	snprint(req, sizeof req,
	    "GET %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: harvey-browser\r\n"
	    "Connection: close\r\n\r\n", path, host);
	cfd = -1;
	fd = dial(netmkaddr(host, "tcp", port), nil, nil, &cfd);
	if(fd < 0){
		qlock(&weblock);
		snprint(status, sizeof status, "error: dial %s: %r", host);
		qunlock(&weblock);
		if(cfd >= 0)
			close(cfd);
		return;
	}
	if(write(fd, req, strlen(req)) != strlen(req)){
		qlock(&weblock);
		snprint(status, sizeof status, "error: write: %r");
		qunlock(&weblock);
		close(fd);
		if(cfd >= 0)
			close(cfd);
		return;
	}

	raw.p = nil;
	raw.n = 0;
	raw.cap = 0;
	while((n = read(fd, buf, sizeof buf)) > 0){
		if(raw.n + n > 8*1024*1024){
			snprint(status, sizeof status, "error: response too large");
			break;
		}
		bufadd(&raw, buf, n);
	}
	close(fd);
	if(cfd >= 0)
		close(cfd);
	if(raw.p != nil){
		bufgrow(&raw, 1);
		raw.p[raw.n] = 0;
	}
	if(raw.p == nil){
		qlock(&weblock);
		snprint(status, sizeof status, "error: no response: %r");
		qunlock(&weblock);
		return;
	}

	code = 0;
	if(strncmp(raw.p, "HTTP/", 5) == 0){
		hdr = strchr(raw.p, ' ');
		if(hdr != nil)
			code = atoi(hdr + 1);
	}
	end = nil;
	for(n = 0; n + 3 < raw.n; n++)
		if(raw.p[n] == '\r' && raw.p[n+1] == '\n' &&
		   raw.p[n+2] == '\r' && raw.p[n+3] == '\n'){
			end = raw.p + n + 4;
			break;
		}
	if(end == nil){
		for(n = 0; n + 1 < raw.n; n++)
			if(raw.p[n] == '\n' && raw.p[n+1] == '\n'){
				end = raw.p + n + 2;
				break;
			}
	}

	qlock(&weblock);
	body.n = 0;
	if(end != nil)
		bufadd(&body, end, raw.n - (end - raw.p));
	else
		bufadd(&body, raw.p, raw.n);
	if(code == 0)
		snprint(status, sizeof status, "error: malformed response");
	else if(code >= 200 && code < 400)
		snprint(status, sizeof status, "ok %d", code);
	else
		snprint(status, sizeof status, "error: http %d", code);
	gen++;
	qunlock(&weblock);
	free(raw.p);
}

static void
webread(Req *r)
{
	char *aux, buf[32];

	aux = r->fid->file->aux;
	if(strcmp(aux, "gen") == 0){
		qlock(&weblock);
		snprint(buf, sizeof buf, "%lud\n", gen);
		qunlock(&weblock);
		readbuf(r, buf, strlen(buf));
	} else if(strcmp(aux, "src") == 0){
		qlock(&weblock);
		readbuf(r, body.n ? body.p : "", body.n);
		qunlock(&weblock);
	} else if(strcmp(aux, "status") == 0){
		qlock(&weblock);
		snprint(buf, sizeof buf, "%s\n", status);
		qunlock(&weblock);
		readbuf(r, buf, strlen(buf));
	} else {
		respond(r, "bad file");
		return;
	}
	respond(r, nil);
}

static void
webwrite(Req *r)
{
	char *aux, *url;

	aux = r->fid->file->aux;
	if(strcmp(aux, "ctl") == 0){
		qlock(&weblock);
		body.n = 0;
		status[0] = 0;
		gen++;
		qunlock(&weblock);
		r->ofcall.count = r->ifcall.count;
		respond(r, nil);
		return;
	}
	if(strcmp(aux, "url") != 0){
		respond(r, "read-only");
		return;
	}
	url = malloc(r->ifcall.count + 1);
	if(url == nil){
		respond(r, "out of memory");
		return;
	}
	memmove(url, r->ifcall.data, r->ifcall.count);
	url[r->ifcall.count] = 0;
	/* trim the newline a shell or file write usually leaves */
	while(*url && (url[strlen(url)-1] == '\n' || url[strlen(url)-1] == ' '))
		url[strlen(url)-1] = 0;
	fetch(url);
	free(url);
	r->ofcall.count = r->ifcall.count;
	respond(r, nil);
}

void
webfsserve(int fd)
{
	Srv s;
	File *f;
	static struct {
		char	*name;
		u32	mode;
	} files[] = {
		{ "url", 0222 }, { "src", 0444 }, { "status", 0444 },
		{ "gen", 0444 }, { "ctl", 0222 },
	};
	int i;

	memset(&s, 0, sizeof s);
	s.tree = alloctree("browser", "browser", DMDIR|0555, nil);
	if(s.tree == nil)
		sysfatal("webfs: alloctree: %r");
	for(i = 0; i < nelem(files); i++){
		f = createfile(s.tree->root, files[i].name, "browser",
			       files[i].mode, files[i].name);
		if(f == nil)
			sysfatal("webfs: create %s: %r", files[i].name);
		closefile(f);
	}
	s.read = webread;
	s.write = webwrite;
	s.infd = fd;
	s.outfd = fd;
	s.msize = 32768;
	s.threaded = 0;		/* fetch runs in this process */
	srv(&s);
}

void
webfsserver(char *name)
{
	int fd;

	fd = ringlisten(name);
	if(fd >= 0)
		webfsserve(fd);
}
