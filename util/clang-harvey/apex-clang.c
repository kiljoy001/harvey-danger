/*
 * apex-clang: the APEX C compiler driver for 9front/arm64.
 *
 * Supplies the cross target, the APEX and compiler headers, the linker
 * script and the on-9front libraries, then hands the user's arguments to
 * the clang driver unchanged.  Link flags are omitted for -c/-S/-E/-M.
 */
#include <unistd.h>
#include <string.h>

static char *base[] = {
	"-target", "aarch64-unknown-linux-elf",
	"-nostdlibinc", "-ffreestanding", "-fno-builtin",
	"-mstrict-align", "-fcommon",
	"-D_SUSV2_SOURCE", "-D_POSIX_SOURCE", "-D_LIMITS_EXTENSION",
	"-D_GNU_SOURCE", "-DHARVEY", "-D_PLAN9_SOURCE",
	"-D_BSD_EXTENSION", "-DIEEE_8087", "-DPLAN9FRONT",
	"-resource-dir", "/shr/lib/clang/22",
	"-I", "/shr/here", "-I", "/shr/include",
	"-I", "/shr/aarch64", "-I", "/shr/internal",
	"-no-canonical-prefixes",
	0
};

static char *linkf[] = {
	"--ld-path=/shr/ld.lld",
	"-static", "-nostdlib",
	"-Wl,-T,/shr/hello.ld",
	"-Wl,-e,_start", "-Wl,-u,_start",
	"-Wl,-z,max-page-size=4096",
	0
};

int
main(int argc, char **argv)
{
	char *av[128];
	int i, n, link;

	link = 1;
	for(i = 1; i < argc; i++){
		if(strcmp(argv[i], "-c") == 0
		|| strcmp(argv[i], "-S") == 0
		|| strcmp(argv[i], "-E") == 0
		|| strcmp(argv[i], "-fsyntax-only") == 0
		|| strcmp(argv[i], "-M") == 0
		|| strcmp(argv[i], "-MM") == 0)
			link = 0;
	}
	n = 0;
	av[n++] = "/shr/clang";
	for(i = 0; base[i] != 0; i++)
		av[n++] = base[i];
	if(link)
		for(i = 0; linkf[i] != 0; i++)
			av[n++] = linkf[i];
	for(i = 1; i < argc; i++)
		av[n++] = argv[i];
	av[n] = 0;
	execv("/shr/clang", av);
	return 1;
}
