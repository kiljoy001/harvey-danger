/*
 * Stack protector support for the ARM32 kernel.  Build only with
 * ARM32DEBUG=1: the default kernel keeps -fno-stack-protector and has no
 * reference to either symbol.
 */
#include "u.h"
#include "../port/lib.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"

u32 __stack_chk_guard = 0x9e3779b9;

void
__stack_chk_fail(void)
{
	panic("stack smashing detected");
}
