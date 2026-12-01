/*
 * ringfs.c - named transports for the browser stage servers.
 *
 * Two transports share one API:
 *
 *	#~	the 9ring shared-memory device (local stages)
 *	il!	the kernel IL stack (remote stages, e.g. a js engine on a
 *		CPU server).  tcp! is accepted too for the HTTP edge.
 *
 * #~ layout (see sys/src/9/port/dev9ring.c):
 *
 *	#~!name/announce	hold the service open (owner only)
 *	#~!name/listen		accept one client -> 9P byte stream
 *	#~name/connect		connect to it     -> 9P byte stream
 *
 * The names are global to the device and scoped to the owning user, so a
 * pipeline picks a unique per-tab prefix rather than relying on the mount
 * namespace for isolation.
 *
 * For a network name the serving stage owns the announce (the controller
 * cannot announce a port for another process): ringannounce() is a no-op
 * and ringlisten() announces, listens and accepts.  The consumer dials
 * the name and mounts with the control fd dial returns, so 9P
 * authentication works when the remote server wants it.
 */

#include <u.h>
#include <libc.h>

int
ringannounce(char *name)
{
	char path[128];

	if(strncmp(name, "il!", 3) == 0 || strncmp(name, "tcp!", 4) == 0){
		/*
		 * The stage announces in ringlisten(); the controller only
		 * needs a held descriptor for its bookkeeping.
		 */
		return dup(0, -1);
	}
	snprint(path, sizeof path, "#~!%s/announce", name);
	return open(path, OREAD);
}

int
ringlisten(char *name)
{
	char path[128];
	static int hold = -1;
	int ctl, lfd, dfd;

	if(strncmp(name, "il!", 3) == 0 || strncmp(name, "tcp!", 4) == 0){
		char dir[NETPATHLEN], cdir[NETPATHLEN];

		ctl = announce(name, dir);
		if(ctl < 0)
			return -1;
		lfd = listen(dir, cdir);
		if(lfd < 0){
			close(ctl);
			return -1;
		}
		dfd = accept(lfd, cdir);
		if(dfd < 0){
			close(lfd);
			close(ctl);
			return -1;
		}
		/*
		 * Keep announce and the connection's control channel open
		 * for the life of the stage; the one-client serve loop exits
		 * after the connection closes.
		 */
		if(hold >= 0)
			close(hold);
		hold = dup(ctl, -1);
		if(hold < 0)
			hold = ctl;
		return dfd;
	}
	snprint(path, sizeof path, "#~!%s/listen", name);
	return open(path, ORDWR);
}

int
ringconnect(char *name)
{
	char path[128];

	/*
	 * Only ringmount uses this; network names need the control fd, so
	 * they are handled there.
	 */
	if(strncmp(name, "il!", 3) == 0 || strncmp(name, "tcp!", 4) == 0)
		return -1;
	snprint(path, sizeof path, "#~%s/connect", name);
	return open(path, ORDWR);
}

int
ringmount(char *name, char *mtpt)
{
	int fd, r, i, cfd;

	if(strncmp(name, "il!", 3) == 0 || strncmp(name, "tcp!", 4) == 0){
		/*
		 * The serving stage may not have announced yet; retry while
		 * it starts.  dial() resolves through cs, so il!host!port
		 * works with names as well as addresses.
		 */
		for(i = 0; i < 50; i++){
			cfd = -1;
			fd = dial(name, nil, nil, &cfd);
			if(fd >= 0){
				r = mount(fd, cfd, mtpt, MREPL, "");
				close(fd);
				return r;
			}
			sleep(100);
		}
		return -1;
	}
	fd = ringconnect(name);
	if(fd < 0)
		return -1;
	r = mount(fd, -1, mtpt, MREPL, "");
	close(fd);
	return r;
}
