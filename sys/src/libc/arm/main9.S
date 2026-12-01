/*
 * This file is part of the Harvey operating system. It is subject to the
 * license terms of the GNU GPL v2 in the top-level LICENSE.gpl file.
 */
#define NPRIVATES 16

	.syntax unified
	.arch armv7-a
	.arm
	.text
	.balign 4
	.globl _main
	.type _main, %function
_main:
	/* sysexecregs supplies argc in r0, argv in r1, Tos in r2. */
	ldr	r3, =_tos
	str	r2, [r3]
	sub	sp, sp, #(NPRIVATES * 4)
	bic	sp, sp, #7
	ldr	r3, =_privates
	str	sp, [r3]
	mov	r2, #NPRIVATES
	ldr	r3, =_nprivates
	str	r2, [r3]
	sub	sp, sp, #64
	bl	main
	ldr	r0, =.Lmain
	bl	_exits
1:	b	1b

	.globl gettls0
	.type gettls0, %function
gettls0:
	mov	r0, #0
	bx	lr

	.section .rodata
.Lmain:
	.asciz "main"
