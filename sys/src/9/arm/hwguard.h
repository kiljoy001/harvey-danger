/*
 * Guarded MMIO access.  A kernel data abort is recovered instead of
 * panicking, so a gated or wrong-mapped register shows up as one line
 * and probing continues.  See hwguard.c for the limits.
 */
#ifndef HARVEY_ARM_HWGUARD_H
#define HARVEY_ARM_HWGUARD_H

u32	hwrd(u32, char *);
void	hwwr(u32, u32, char *);
int	hwfault(u32);

#ifdef ARM32TESTGUARD
void	hwguardtest(void);
#endif

#endif
