/*
 * apexfree - regression probe for the aligned-allocation free path.
 *
 * util/libcxx/compat.cpp's posix_memalign used to return an interior
 * pointer whose base free() could not recover.  Run this with an
 * alignment above 16 (e.g. "apexfree 64 65536") and it must reach
 * "apexfree freed" instead of faulting in the allocator.
 */

#include <cstdio>
#include <cstdlib>

int main(int argc, char **argv) {
    size_t align = argc > 1 ? strtoul(argv[1], 0, 0) : 65536;
    size_t n = argc > 2 ? strtoul(argv[2], 0, 0) : 4u * 1024u * 1024u;
    void *p = nullptr;
    int r = posix_memalign(&p, align, n);
    printf("apexfree align=%lu n=%lu r=%d p=%p\n",
           (unsigned long)align, (unsigned long)n, r, p);
    fflush(stdout);
    free(p);
    printf("apexfree freed\n");
    fflush(stdout);
    return 0;
}
