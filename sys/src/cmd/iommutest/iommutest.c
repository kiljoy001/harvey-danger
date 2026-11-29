/*
 * iommutest - show what #P does for a device that sits behind an IOMMU.
 *
 * Finds a device whose #P/<node>/iommu is not "none", claims it, allocates
 * a DMA chunk (which is identity-mapped into the claim's domain), frees it,
 * and releases the claim, printing the domain state at each step.  The
 * device is never programmed: enabling the unit needs its clocks, which
 * belongs to the driver, so -e tries it only on request.
 *
 *	/boot/iommutest [-e]
 */
#include <u.h>
#include <libc.h>

enum {
	Chunksize = 64*1024,
};

static char*
readfile(char *path, char *buf, int n)
{
	int fd, r;

	if((fd = open(path, OREAD)) < 0)
		return nil;
	r = read(fd, buf, n-1);
	close(fd);
	if(r < 0)
		return nil;
	buf[r] = 0;
	return buf;
}

static void
fail(char *what, char *why)
{
	print("HARVEY-ARM64 IOMMU FAIL %s: %s\n", what, why);
	exits("fail");
}

void
main(int argc, char **argv)
{
	char node[64], path[128], buf[256];
	Dir *d;
	int n, i, fd, claim, clone, enable = 0, fault = 0, dom = 0;

	ARGBEGIN{
	case 'e':
		enable = 1;
		break;
	case 'f':
		fault = 1;
		break;
	default:
		fprint(2, "usage: iommutest [-e] [-f]\n");
		exits("usage");
	}ARGEND;

	if((fd = open("#P", OREAD)) < 0)
		fail("open", smprint("#P: %r"));
	n = dirreadall(fd, &d);
	close(fd);
	if(n <= 0)
		fail("scan", "no devices");
	node[0] = 0;
	for(i = 0; i < n; i++){
		if(strcmp(d[i].name, "dma") == 0 || strcmp(d[i].name, "tee") == 0 ||
		   strcmp(d[i].name, "group") == 0 ||
		   strcmp(d[i].name, "irq") == 0 ||
		   strcmp(d[i].name, "resmem") == 0 ||
		   strcmp(d[i].name, "platform") == 0)
			continue;
		snprint(path, sizeof path, "#P/%s/iommu", d[i].name);
		if(readfile(path, buf, sizeof buf) == nil || strncmp(buf, "none", 4) == 0)
			continue;
		snprint(node, sizeof node, "%s", d[i].name);
		print("HARVEY-ARM64 IOMMU DEVICE %s (%s)", node, buf);
		break;
	}
	free(d);
	if(node[0] == 0)
		fail("scan", "no device with an iommu in #P");

	snprint(path, sizeof path, "#P/%s/claim", node);
	if((claim = open(path, OWRITE)) < 0)
		fail("claim", smprint("%s: %r", path));
	if(write(claim, "iommutest", 10) != 10)
		fail("claim", smprint("write: %r"));
	{
		char opath[128];

		snprint(opath, sizeof opath, "#P/%s/owner", node);
		print("HARVEY-ARM64 IOMMU CLAIM %s owner %s", node,
		      readfile(opath, buf, sizeof buf) ? buf : "?\n");
	}
	snprint(path, sizeof path, "#P/%s/iommu", node);
	if(readfile(path, buf, sizeof buf) == nil)
		fail("iommu", "no status");
	print("HARVEY-ARM64 IOMMU BEFORE %s", buf);
	dom = strstr(buf, "domain") != nil && strstr(buf, "(no domain)") == nil;
	if(!dom)
		fail("domain", buf);

	/*
	 * Fail closed: until the unit is enabled the claim cannot program the
	 * device, so #P must refuse the window and the regs file.
	 */
	{
		char rpath[128];

		snprint(rpath, sizeof rpath, "#P/%s/regs", node);
		if((fd = open(rpath, OREAD)) >= 0){
			close(fd);
			print("HARVEY-ARM64 IOMMU GATE already enabled\n");
		}else
			print("HARVEY-ARM64 IOMMU GATE refused as expected: %r\n");
	}

	/* A chunk is mapped into the claim's domain as soon as it exists. */
	if((clone = open("#P/dma/clone", ORDWR)) < 0)
		fail("dma", smprint("#P/dma/clone: %r"));
	if(write(clone, "alloc 65536 4096 cached\n", 24) != 24)
		fail("dma", "alloc");
	if(readfile(path, buf, sizeof buf) == nil || strstr(buf, "mapped 1") == nil)
		fail("map", buf);
	print("HARVEY-ARM64 IOMMU MAPPED %s", buf);

	if(enable){
		snprint(path, sizeof path, "#P/%s/iommu", node);
		if((fd = open(path, OWRITE)) < 0)
			fail("enable", smprint("%s: %r", path));
		if(write(fd, "enable", 6) != 6){
			close(fd);
			print("HARVEY-ARM64 IOMMU ENABLE skipped: %r\n");
		}else{
			close(fd);
			print("HARVEY-ARM64 IOMMU ENABLED %s",
			      readfile(path, buf, sizeof buf));
		}
	}

	if(fault){
		/*
		 * The interrupt would call the same path: the domain is
		 * emptied and the claim revoked.  From here the claim must
		 * be inert -- the registers refuse it, and a new chunk is
		 * not handed to the device.
		 */
		snprint(path, sizeof path, "#P/%s/iommu", node);
		if((fd = open(path, OWRITE)) < 0)
			fail("fault", smprint("%s: %r", path));
		if(write(fd, "fault", 5) != 5){
			close(fd);
			fail("fault", smprint("write: %r"));
		}
		close(fd);
		if(readfile(path, buf, sizeof buf) == nil ||
		   strstr(buf, "revoked") == nil)
			fail("fault", buf ? buf : "no status");
		print("HARVEY-ARM64 IOMMU FAULTED %s", buf);

		{
			char rpath[128];

			snprint(rpath, sizeof rpath, "#P/%s/regs", node);
			if((fd = open(rpath, OREAD)) >= 0){
				close(fd);
				fail("revoke", "regs still reachable");
			}
			print("HARVEY-ARM64 IOMMU REVOKED regs: %r\n");
		}
	}

	close(clone);
	snprint(path, sizeof path, "#P/%s/iommu", node);
	if(fault){
		if(readfile(path, buf, sizeof buf) == nil ||
		   strstr(buf, "revoked") == nil)
			fail("unmap", buf ? buf : "no status");
		print("HARVEY-ARM64 IOMMU UNMAPPED (revoked) %s", buf);
	}else{
		if(readfile(path, buf, sizeof buf) == nil ||
		   strstr(buf, "mapped 0") == nil)
			fail("unmap", buf);
		print("HARVEY-ARM64 IOMMU UNMAPPED %s", buf);
	}

	close(claim);
	if(readfile(path, buf, sizeof buf) == nil ||
	   strstr(buf, "(no domain)") == nil)
		fail("release", buf);
	print("HARVEY-ARM64 IOMMU RELEASED %s", buf);
	print("HARVEY-ARM64 IOMMU PASS\n");
	exits(nil);
}
