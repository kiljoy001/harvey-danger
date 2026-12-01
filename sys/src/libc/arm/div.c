/*
 * This file is part of the Harvey operating system. It is subject to the
 * license terms of the GNU GPL v2 in the top-level LICENSE.gpl file.
 *
 * Freestanding ARM EABI 32-bit integer division and memory intrinsics.
 */
typedef unsigned int u32;
typedef int i32;

static u32
udivmod(u32 n, u32 d, u32 *rp)
{
	u32 q = 0, r = 0;
	int i;

	if(d == 0){
		if(rp)
			*rp = 0;
		return 0;
	}
	for(i = 31; i >= 0; i--){
		r = (r << 1) | ((n >> i) & 1);
		if(r >= d){
			r -= d;
			q |= 1u << i;
		}
	}
	if(rp)
		*rp = r;
	return q;
}

u32
__aeabi_uidiv(u32 n, u32 d)
{
	return udivmod(n, d, 0);
}

/*
 * The EABI contract is quotient in r0 and remainder in r1, not a struct
 * return (which would put a hidden destination pointer in r0).  Pack the
 * pair in a 64-bit value: the low word lands in r0, the high word in r1.
 * This is the same bug the kernel copy had (sys/src/9/arm/div.c); rc and
 * every program that uses % or / on 32-bit ints links this one.
 */
unsigned long long
__aeabi_uidivmod(u32 n, u32 d)
{
	u32 rem, quot;

	quot = udivmod(n, d, &rem);
	return ((unsigned long long)rem << 32) | quot;
}

i32
__aeabi_idiv(i32 n, i32 d)
{
	int qneg = (n < 0) ^ (d < 0);
	u32 un = n < 0 ? -(u32)n : (u32)n;
	u32 ud = d < 0 ? -(u32)d : (u32)d;
	u32 q = udivmod(un, ud, 0);

	return qneg ? -(i32)q : (i32)q;
}

unsigned long long
__aeabi_idivmod(i32 n, i32 d)
{
	int qneg = (n < 0) ^ (d < 0);
	int rneg = (n < 0);
	u32 un = n < 0 ? -(u32)n : (u32)n;
	u32 ud = d < 0 ? -(u32)d : (u32)d;
	u32 rem, quot;

	quot = udivmod(un, ud, &rem);
	return ((unsigned long long)(u32)(rneg ? -(i32)rem : (i32)rem) << 32) |
		(u32)(qneg ? -(i32)quot : (i32)quot);
}

void *
__aeabi_memcpy(void *d, const void *s, unsigned int n)
{
	unsigned char *dp = d;
	const unsigned char *sp = s;

	while(n-- > 0)
		*dp++ = *sp++;
	return d;
}

void *__aeabi_memcpy4(void *d, const void *s, unsigned int n) { return __aeabi_memcpy(d, s, n); }
void *__aeabi_memcpy8(void *d, const void *s, unsigned int n) { return __aeabi_memcpy(d, s, n); }

void *
__aeabi_memmove(void *d, const void *s, unsigned int n)
{
	unsigned char *dp = d;
	const unsigned char *sp = s;

	if(dp < sp){
		while(n-- > 0)
			*dp++ = *sp++;
	}else{
		dp += n;
		sp += n;
		while(n-- > 0)
			*--dp = *--sp;
	}
	return d;
}

void *__aeabi_memmove4(void *d, const void *s, unsigned int n) { return __aeabi_memmove(d, s, n); }
void *__aeabi_memmove8(void *d, const void *s, unsigned int n) { return __aeabi_memmove(d, s, n); }

void *
__aeabi_memset(void *d, unsigned int n, int c)
{
	unsigned char *dp = d;

	while(n-- > 0)
		*dp++ = c;
	return d;
}

void *__aeabi_memset4(void *d, unsigned int n, int c) { return __aeabi_memset(d, n, c); }
void *__aeabi_memset8(void *d, unsigned int n, int c) { return __aeabi_memset(d, n, c); }
void *__aeabi_memclr(void *d, unsigned int n) { return __aeabi_memset(d, n, 0); }
void *__aeabi_memclr4(void *d, unsigned int n) { return __aeabi_memset(d, n, 0); }
void *__aeabi_memclr8(void *d, unsigned int n) { return __aeabi_memset(d, n, 0); }
