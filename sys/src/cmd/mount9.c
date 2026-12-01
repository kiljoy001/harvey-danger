/*
 * mount9 - mount a 9P2000 file server reached over the network.
 *
 * The kernel's mount takes a file descriptor that speaks 9P; everything that
 * turns a service into a mount (srv, dial+mount, import) is a user-space
 * convention. This is the smallest useful one: dial, mount, exit. The mount
 * keeps the connection open after this process is gone.
 *
 *	mount9 tcp!192.168.2.2!5650 /n/dig
 *	ls /n/dig/q/newest
 *
 * A channel that already speaks 9P is mounted with -c instead of a dial:
 *
 *	mount9 -c '#9/0' /dis
 *
 * A kernel that has put its own mount on #9/0 (Harvey's init mounts the
 * host gateway at /n/host) leaves that controller busy, so -a tries every
 * controller the device lists and mounts the first free one:
 *
 *	mount9 -a /dis
 */
#include <u.h>
#include <libc.h>

static void
usage(void)
{
	fprint(2, "usage: mount9 [-b] [-C] [-c chan | -a] addr [mntpt]\n");
	fprint(2, "\taddr: net!host!port, e.g. tcp!192.168.2.2!5650\n");
	fprint(2, "\t-c: mount an open 9P channel, e.g. '#9/0' (addr is then\n");
	fprint(2, "\t    omitted and mntpt is required)\n");
	fprint(2, "\t-a: mount the first free virtio-9p controller (#9/N)\n");
	fprint(2, "\tmntpt defaults to /n/<host>\n");
	exits("usage");
}

/* tcp!host!port -> host */
static void
hostof(char *addr, char *buf, int n)
{
	char *p, *q;

	p = strchr(addr, '!');
	if(p == nil){
		snprint(buf, n, "%s", addr);
		return;
	}
	q = strchr(p+1, '!');
	if(q == nil)
		snprint(buf, n, "%s", p+1);
	else
		snprint(buf, n, "%.*s", (int)(q-(p+1)), p+1);
}

/* Open the first #9 controller that no other mount is using. */
static int
autodial(char *buf, int n)
{
	Dir *d;
	char path[64];
	int fd, i, dfd, r, nd;

	dfd = open("#9", OREAD);
	if(dfd < 0)
		return -1;
	nd = dirreadall(dfd, &d);	/* number of entries, not bytes */
	close(dfd);
	if(nd <= 0 || d == nil)
		return -1;
	r = -1;
	for(i = 0; i < nd; i++){
		snprint(path, sizeof path, "#9/%s", d[i].name);
		fd = open(path, ORDWR);
		if(fd >= 0){
			snprint(buf, n, "%s", path);
			r = fd;
			break;
		}
	}
	free(d);
	return r;
}

static int
mkmountpoint(char *mnt)
{
	int fd;

	if(access(mnt, AEXIST) >= 0)
		return 0;
	fd = create(mnt, OREAD, DMDIR|0777);
	if(fd < 0)
		return -1;
	close(fd);
	return 0;
}

void
main(int argc, char **argv)
{
	char host[128], mnt[256], picked[64], *addr, *chan, *mntpt;
	int fd, flags, auto9;

	chan = nil;
	auto9 = 0;
	flags = MAFTER | MCACHE;
	ARGBEGIN{
	case 'b':
		flags &= ~MAFTER;
		flags |= MBEFORE;
		break;
	case 'C':
		flags &= ~MCACHE;
		break;
	case 'c':
		chan = EARGF(usage());
		break;
	case 'a':
		auto9 = 1;
		break;
	default:
		usage();
	}ARGEND

	if(chan != nil || auto9){
		if(argc != 1)
			usage();
		addr = chan != nil ? chan : picked;
		mntpt = argv[0];
	}else{
		if(argc < 1 || argc > 2)
			usage();
		addr = argv[0];
		if(argc == 2){
			mntpt = argv[1];
		}else{
			hostof(addr, host, sizeof host);
			snprint(mnt, sizeof mnt, "/n/%s", host);
			mntpt = mnt;
		}
	}

	if(mkmountpoint(mntpt) < 0)
		fprint(2, "mount9: cannot make %s: %r\n", mntpt);

	if(auto9){
		if((fd = autodial(addr, sizeof picked)) < 0){
			fprint(2, "mount9: no free #9 controller: %r\n");
			exits("open");
		}
	}else if(chan != nil){
		fd = open(chan, ORDWR);
		if(fd < 0){
			fprint(2, "mount9: open %s: %r\n", chan);
			exits("open");
		}
	}else{
		fd = dial(addr, nil, nil, nil);
		if(fd < 0){
			fprint(2, "mount9: dial %s: %r\n", addr);
			exits("dial");
		}
	}
	if(mount(fd, -1, mntpt, flags, "", 'M') < 0){
		fprint(2, "mount9: mount %s on %s: %r\n", addr, mntpt);
		close(fd);
		exits("mount");
	}
	print("mounted %s on %s\n", addr, mntpt);
	exits(nil);
}
