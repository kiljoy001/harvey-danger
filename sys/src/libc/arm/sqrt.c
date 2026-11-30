/*
 * This file is part of the Harvey operating system. It is subject to the
 * license terms of the GNU GPL v2 in the top-level LICENSE.gpl file.
 */
double
sqrt(double x)
{
	double y;

	if(x <= 0.0)
		return 0.0;
	__asm__("vsqrt.f64 %P0, %P1" : "=w"(y) : "w"(x));
	return y;
}
