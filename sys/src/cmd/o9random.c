/*
 * randombytes for the Objective-9C crypto (tweetnacl_p9.c): Harvey's
 * random device.  The o9 services generate Ed25519 keys and Noise
 * nonces with this, so a failure is fatal rather than silently weak.
 */
#include <u.h>
#include <libc.h>

void
randombytes(u8 *p, u64 n)
{
	long r;
	int fd;

	fd = open("/dev/urandom", OREAD);
	if(fd < 0)
		fd = open("/dev/random", OREAD);
	if(fd < 0)
		sysfatal("randombytes: %r");
	while(n > 0){
		r = read(fd, p, n > 0x100000 ? 0x100000 : (long)n);
		if(r <= 0)
			sysfatal("randombytes: %r");
		p += r;
		n -= r;
	}
	close(fd);
}
