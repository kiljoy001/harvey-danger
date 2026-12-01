/*
 * The device table for the runner's own namespace.
 *
 * #U is the Harvey host file system (devharvey.c), #s serves a tree over
 * 9P (devsrv), #M is the mount machinery (devmnt) and #| is pipes.
 * There is deliberately nothing else: /dev/cons, /env, /net and the rest
 * are reachable through #U from the process's own namespace, so the VM
 * does not grow a second console, environment or network stack.
 */
#include "dat.h"
#include "fns.h"
#include "error.h"

extern Dev fsdevtab, mntdevtab, srvdevtab, pipedevtab, dupdevtab;

Dev *devtab[] =
{
	&fsdevtab,
	&mntdevtab,
	&srvdevtab,
	&pipedevtab,
	&dupdevtab,
	nil,
};

void
links(void)
{
}

/* globals the port code expects the host to provide */
ulong	kerndate = 0;		/* devdir's default mtime */

/* devdup's /fd/N/ctl listing wants devprog's formatter, which is not in
 * the build; there is no /fd in the runner's namespace to ask for it. */
int
progfdprint(Chan *c, int fd, int w, char *s, int ns)
{
	USED(c); USED(fd); USED(w); USED(s); USED(ns);
	return 0;
}
