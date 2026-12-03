# Host test for the 9ring duplex SPSC ring buffer header.
# Built with the host compiler; not part of the Harvey kernel build.
HARVEY = ../..

CFLAGS ?= -O2 -g

test_9ring: test_9ring.c $(HARVEY)/sys/include/9ring.h
	$(CC) $(CFLAGS) -I$(HARVEY) -o $@ test_9ring.c

check: test_9ring
	./test_9ring

clean:
	rm -f test_9ring

.PHONY: check clean
