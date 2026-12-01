#include <stddef.h>

/*
 * The prebuilt apex/amd64/lib/libap.a predates the current src/ap sources.
 * These are the pieces libc++/V8 reference that it does not provide; a
 * fresh Harvey libap build supersedes this file.
 */
void *__harvey_main_stack;
size_t __harvey_main_stack_size;

int
__harvey_mempages(unsigned long long *freeb, unsigned long long *totalb)
{
	*freeb = 0;
	*totalb = 0;
	return -1;
}
