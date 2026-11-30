/*
 * Guarded device access.
 *
 * A data abort taken in kernel mode is caught by arm32kernfault() in
 * main.c, which asks hwfault() whether a guarded access is in flight.  If
 * one is, hwfault() longjmps back into the guarded load/store, which prints
 * the address following the tag its caller supplied and returns a defined
 * value.  A gated or wrong-mapped register therefore costs one line of
 * output and the caller continues, instead of panicking the boot.
 *
 * The touch diagnostic (touchhw.c) and the USB bring-up both use this.
 * Callers pass a short tag ("touch", "usb") that appears in the message, so
 * the output still says which block faulted.
 *
 * Limits, stated rather than assumed:
 *   - a precise abort (translation fault, read bus error) is recovered and
 *     the printed address is the faulting one;
 *   - a buffered write can report an imprecise external abort whose DFAR is
 *     UNKNOWN, so the tag/address may be stale;
 *   - a slave that never answers hangs with no abort at all, and only the
 *     caller's before/after prints localise it.
 * See doc/boards/goyave/input-plan.md and doc/boards/goyave/usb-console.md.
 */
#include "u.h"
#include "../port/lib.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"
#include "context.h"
#include "hwguard.h"

static Label hwlabel;
static int hwguard;
static u32 hwval;

/*
 * Called from arm32kernfault() with the fault address.  Returns 0 when no
 * guarded access is active, so the normal fault path runs.
 */
int
hwfault(u32 far)
{
	USED(far);
	if(!hwguard)
		return 0;
	hwguard = 0;
	gotolabel(&hwlabel);
	return 1;
}

u32
hwrd(u32 a, char *tag)
{
	u32 spl;

	spl = splhi();
	hwguard = 1;
	if(slim_setlabel(&hwlabel) == 0){
		hwval = *(volatile u32*)a;
		hwguard = 0;
		splx(spl);
		return hwval;
	}
	hwguard = 0;
	splx(spl);
	print("%s: fault at %#x (read)\n", tag, a);
	return 0;
}

void
hwwr(u32 a, u32 v, char *tag)
{
	u32 spl;

	spl = splhi();
	hwguard = 1;
	if(slim_setlabel(&hwlabel) == 0){
		*(volatile u32*)a = v;
		hwguard = 0;
		splx(spl);
		return;
	}
	hwguard = 0;
	splx(spl);
	print("%s: fault at %#x (write)\n", tag, a);
}

#ifdef ARM32TESTGUARD
/*
 * QEMU-only abort-guard test.  0x90000000 is outside the virt RAM map
 * (arm32mmuinit maps only up to DRAMTOP 0x80000000), so the translation
 * fault is synchronous.  Built only with ARM32TESTGUARD=1|2, never into a
 * board image.
 */
void
hwguardtest(void)
{
	u32 v;

#if ARM32TESTGUARD == 2
	print("guard: read %#x unguarded\n", 0x90000000);
	v = *(volatile u32*)0x90000000;	/* unguarded: must panic */
	print("guard: unguarded read returned %#x\n", v);
#else
	/* 0x90000000: unmapped -> translation fault (precise). */
	print("guard: read %#x\n", 0x90000000);
	v = hwrd(0x90000000, "touch");
	print("guard: guarded read returned %#x\n", v);
	hwwr(0x90000000, 0, "touch");
	print("guard: guarded write returned\n");
	/* 0x10000000: mapped Device on virt but no slave answers. */
	print("guard: read %#x (device hole)\n", 0x10000000);
	v = hwrd(0x10000000, "touch");
	print("guard: guarded device read returned %#x\n", v);
	hwwr(0x10000000, 0, "touch");
	print("guard: guarded device write returned\n");
#endif
	print("guard: done\n");
}
#endif
