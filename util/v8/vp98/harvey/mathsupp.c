/*
 * Float entry points APEX's math/float.c has but neither the Harvey libc
 * nor libc++'s libm_stub do.  Kept separate so the rest of float.c does
 * not collide with libm_stub.
 */
#include <math.h>
#include <stdint.h>
#include <string.h>

float
modff(float x, float *iptr)
{
	double ip;

	x = (float)modf((double)x, &ip);
	*iptr = (float)ip;
	return x;
}

float
nearbyintf(float x)
{
	return (float)nearbyint((double)x);
}

float
nextafterf(float x, float y)
{
	uint32_t u;

	if(isnan(x) || isnan(y))
		return x + y;
	if(x == y)
		return y;
	if(x == 0.0f)
		return y > 0.0f ? 0x1p-149f : -0x1p-149f;
	memcpy(&u, &x, sizeof u);
	if((y > x) == (x > 0.0f))
		u++;
	else
		u--;
	memcpy(&x, &u, sizeof x);
	return x;
}
