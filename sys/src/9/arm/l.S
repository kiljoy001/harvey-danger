/*
 * This file is part of the Harvey operating system. It is subject to the
 * license terms of the GNU GPL v2 in LICENSE.gpl found in the top-level
 * directory of this distribution at http://www.gnu.org/licenses/gpl-2.0.txt
 *
 * ARMv7-A entry, exception vectors and coprocessor helpers.
 */

	.syntax unified
	.arch armv7-a
	.fpu vfpv3-d16
	.arm

	.section .text.head, "ax"
	.balign 16
	.global _start
_start:
	cpsid	if			/* no interrupts until the vectors exist */

	ldr	sp, =_boot_stack_top

	/*
	 * Every exception mode has a banked SP.  Give IRQ, abort, undefined
	 * and FIQ their own small stacks before anything can fault; a fault
	 * taken with an uninitialised SP corrupts whatever it lands on.
	 */
	cps	#0x12			/* IRQ */
	ldr	sp, =_irq_stack_top
	cps	#0x17			/* ABT */
	ldr	sp, =_abort_stack_top
	cps	#0x1b			/* UND */
	ldr	sp, =_und_stack_top
	cps	#0x11			/* FIQ */
	ldr	sp, =_fiq_stack_top
	cps	#0x13			/* back to SVC */
	ldr	sp, =_boot_stack_top

	/* Enable CP10/CP11 (VFPv3-D16) for kernel & userland softfp ABI. */
	mrc	p15, 0, r0, c1, c0, 2
	orr	r0, r0, #(0xf << 20)
	mcr	p15, 0, r0, c1, c0, 2
	isb
	mov	r0, #(1 << 30)
	vmsr	fpexc, r0

	mov	r4, r2			/* keep the DTB across bss clearing */

	/* clear .bss (the MMU is still off; these are physical addresses) */
	ldr	r0, =__bss_start
	ldr	r1, =__bss_end
	mov	r2, #0
	mov	r3, #0
1:	cmp	r0, r1
	strlo	r2, [r0], #4
	blo	1b

	mov	r0, r4			/* Linux/ARM boot protocol: r2 = DTB */
	bl	arm32main

2:	wfi
	b	2b

/*
 * Exception vectors.
 *
 * A non-secure PL1 guest ignores writes to VBAR, so the table is copied
 * to the high-vector page (0xffff0000) once the MMU maps it.  The entries
 * therefore have to be position-independent: eight LDRs whose literal
 * pool follows the table, copied along with it.
 */
	.section .vectors, "ax"
	.balign 32
	.global arm32vectors
arm32vectors:
	ldr	pc, [pc, #24]		/* 0x00 reset */
	ldr	pc, [pc, #24]		/* 0x04 undefined instruction */
	ldr	pc, [pc, #24]		/* 0x08 supervisor call */
	ldr	pc, [pc, #24]		/* 0x0c prefetch abort */
	ldr	pc, [pc, #24]		/* 0x10 data abort */
	ldr	pc, [pc, #24]		/* 0x14 reserved */
	ldr	pc, [pc, #24]		/* 0x18 interrupt request */
	ldr	pc, [pc, #24]		/* 0x1c fast interrupt */
	.word	arm32reset
	.word	arm32undef
	.word	arm32svc
	.word	arm32pabort
	.word	arm32dabort
	.word	arm32reserved
	.word	arm32irq
	.word	arm32fiq
	.global arm32vectors_end
arm32vectors_end:

arm32reset:
	b	arm32fault

arm32undef:
	b	arm32fault

arm32reserved:
	b	arm32fault

arm32fiq:
	b	arm32fault

	.balign 4
arm32fault:
	mov	r0, lr
	bl	arm32unexpected
3:	wfi
	b	3b

/*
 * IRQ: LR_irq holds the interrupted PC + 4.  Push the exception return
 * state on the SVC stack, then handle the interrupt with interrupts
 * disabled, and return through RFE.
 */
	.balign 4
arm32irq:
	sub	lr, lr, #4
	srsdb	sp!, #0x13		/* save LR_irq, SPSR_irq on SVC stack */
	cpsid	if, #0x13
	push	{r0-r4, r12, lr}
	sub	sp, sp, #12
	stmia	sp, {sp, lr}^		/* preserve user bank across preemption */
	mov	r4, sp
	bic	sp, sp, #7		/* guarantee 8-byte AAPCS stack alignment */
	bl	arm32irqhandler
	mov	sp, r4
	ldmia	sp, {sp, lr}^
	add	sp, sp, #12
	pop	{r0-r4, r12, lr}
	rfeia	sp!

/*
 * SVC: the kernel's own software interrupts (and, later, syscalls from
 * user mode).  Return by restoring CPSR from SPSR.
 */
	.balign 4
arm32svc:
	/*
	 * SVC from user mode.  The S-bit form of STM/LDM (the ^ suffix)
	 * accesses the user bank, which is how the user's r13/r14 reach
	 * the Ureg without switching modes (CPS to user cannot be undone).
	 *
	 * Frame layout, low to high:
	 *   r0-r12, sp, lr      (15 words, written by STMIA ^)
	 *   pc, psr             (the exception return frame from SRSDB)
	 * The Ureg's pc/psr fields therefore *are* the exception return
	 * frame: a syscall that rewrites them (exec) changes where RFEIA
	 * returns to.
	 */
	srsdb	sp!, #0x13		/* user pc, psr */
	cpsid	if, #0x13
	sub	sp, sp, #(15*4)		/* Ureg base */
	stmia	sp, {r0-r14}^		/* user r0-r12, sp, lr */
	sub	sp, sp, #12		/* 8-byte aligned C frame */
	add	r0, sp, #12		/* Ureg* */
	bl	arm32syscall
	add	sp, sp, #12		/* back to the register block */
	ldmia	sp, {r0-r14}^
	add	sp, sp, #(15*4)		/* -> pc, psr */
	rfeia	sp!

/*
 * void arm32enteruser(u32 entry, u32 sp)
 *
 * Enter user mode for the first time.  The SVC bank keeps the kernel
 * stack; only the user bank's sp is set.
 */
	.balign 4
	.global arm32enteruser
arm32enteruser:
	/*
	 * Restore the user register bank from a zeroed frame (S-bit LDM
	 * writes the user bank, including its sp), then return through
	 * SPSR so the first fetch is from user memory.  Switching modes
	 * with MSR would fetch the next instruction from kernel text,
	 * which is mapped privileged-only.
	 */
	stmdb	sp!, {r0, r1}		/* entry, user sp */
	sub	sp, sp, #(15*4)
	mov	r2, #0
	mov	r3, sp
	mov	r4, #15
1:	str	r2, [r3], #4
	subs	r4, r4, #1
	bne	1b
	add	r5, sp, #(15*4)
	ldr	r6, [r5, #4]		/* user sp */
	str	r6, [sp, #(13*4)]
	ldmia	sp, {r0-r14}^		/* user bank: r0-r12, sp, lr */
	add	sp, sp, #(15*4)
	ldr	r4, [sp]		/* entry */
	mov	r5, #0x10		/* user mode, IRQs enabled */
	msr	spsr_cxsf, r5
	add	sp, sp, #8
	movs	pc, r4

/*
 * void arm32enterureg(Ureg *r)
 *
 * Enter user mode from a full Ureg frame placed at the top of the child's
 * kernel stack by sysrforkchild().
 */
	.balign 4
	.global arm32enterureg
arm32enterureg:
	mov	sp, r0
	ldmia	sp, {r0-r14}^
	add	sp, sp, #(15*4)
	rfeia	sp!

/*
 * VFPv3-D16 context save/restore (PFPU: u64 d[32] at +0, u32 fpscr at +256).
 */
	.balign 4
	.global arm32fpsave
arm32fpsave:
	vstmia	r0, {d0-d15}
	vmrs	r1, fpscr
	str	r1, [r0, #256]
	bx	lr

	.global arm32fprestore
arm32fprestore:
	vldmia	r0, {d0-d15}
	ldr	r1, [r0, #256]
	vmsr	fpscr, r1
	bx	lr

/*
 * Aborts.
 *
 * The fault kind (1 = instruction fetch, 0 = data) cannot be carried in
 * r0-r12: those registers are shared with user mode, so stashing the
 * kind there before the frame is built would replace the interrupted
 * user register with the kind.  That is exactly what went wrong when
 * main() took a stack page fault at its frame store: r1 (the store
 * address) came back as 0 and the instruction retried against address
 * 0.  Pick the path in the entry stub instead, and set r1 only after
 * the user registers have been saved.
 *
 * A fault from user mode builds a full Ureg and returns through RFEIA.
 * A fault from kernel mode is the kernel touching a demand-paged user
 * page, which is ordinary here: the process's table is loaded while
 * kernel code runs.  Those must NOT use the S-bit STM/LDM: the ^ forms
 * address the *user* bank, so restoring them would overwrite the live
 * kernel registers with whatever the user bank last held.  Save just
 * the caller-saved registers and return to the interrupted instruction
 * with the untouched frame.
 */
	.balign 4
arm32pabort:
	sub	lr, lr, #4		/* faulting instruction */
	b	arm32abortp

	.balign 4
arm32dabort:
	sub	lr, lr, #8		/* faulting instruction */
	b	arm32abortd

arm32abortp:
	srsdb	sp!, #0x13		/* pc, interrupted psr */
	cpsid	if, #0x13
	stmdb	sp!, {r12}		/* scratch, also user state */
	ldr	r12, [sp, #8]		/* interrupted psr */
	and	r12, r12, #0x1f		/* interrupted mode */
	cmp	r12, #0x10		/* user? */
	beq	1f
	ldmia	sp!, {r12}
	b	arm32abortpk

1:	ldmia	sp!, {r12}
	mov	lr, #1			/* kind; the user lr is banked */
	b	arm32userabort

arm32abortd:
	srsdb	sp!, #0x13		/* pc, interrupted psr */
	cpsid	if, #0x13
	stmdb	sp!, {r12}		/* scratch, also user state */
	ldr	r12, [sp, #8]		/* interrupted psr */
	and	r12, r12, #0x1f		/* interrupted mode */
	cmp	r12, #0x10		/* user? */
	beq	1f
	ldmia	sp!, {r12}
	b	arm32abortdk

1:	ldmia	sp!, {r12}
	mov	lr, #0			/* kind; the user lr is banked */
	b	arm32userabort

arm32abortpk:
	/* Kernel-mode fault. */
	sub	sp, sp, #(8*4)
	stmia	sp, {r0-r4, r12, lr}
	ldr	r0, [sp, #(8*4)]	/* interrupted pc */
	mov	r1, #1
	bl	arm32kernfault
	ldmia	sp, {r0-r4, r12, lr}
	add	sp, sp, #(8*4)
	rfeia	sp!

arm32abortdk:
	/* Kernel-mode fault. */
	sub	sp, sp, #(8*4)
	stmia	sp, {r0-r4, r12, lr}
	ldr	r0, [sp, #(8*4)]	/* interrupted pc */
	mov	r1, #0
	bl	arm32kernfault
	ldmia	sp, {r0-r4, r12, lr}
	add	sp, sp, #(8*4)
	rfeia	sp!

arm32userabort:
	sub	sp, sp, #(18*4)		/* 15 regs + pc + psr + pad */
	stmia	sp, {r0-r14}^		/* user r0-r12, sp, lr */
	add	r2, sp, #(18*4)
	ldr	r3, [r2]
	ldr	r4, [r2, #4]
	str	r3, [sp, #(15*4)]	/* Ureg.pc */
	str	r4, [sp, #(16*4)]	/* Ureg.psr */
	mov	r0, sp
	mov	r1, lr			/* kind from the entry path */
	bl	arm32pagefault
	ldmia	sp, {r0-r14}^
	add	sp, sp, #(18*4)
	rfeia	sp!

/*
 * Coprocessor helpers.  Kept in assembly so the C code stays readable.
 */
	.text
	.balign 4
	.global arm32setttbr0
arm32setttbr0:
	mcr	p15, 0, r0, c2, c0, 0
	dsb
	isb
	bx	lr

	.global arm32setdacr
arm32setdacr:
	mcr	p15, 0, r0, c3, c0, 0
	isb
	bx	lr

	.global arm32sethighvectors
arm32sethighvectors:
	mrc	p15, 0, r0, c1, c0, 0
	orr	r0, r0, #(1 << 13)	/* V: vectors at 0xffff0000 */
	mcr	p15, 0, r0, c1, c0, 0
	isb
	bx	lr

	.global arm32tlbflush
arm32tlbflush:
	mov	r0, #0
	mcr	p15, 0, r0, c8, c7, 0	/* TLBIALL */
	dsb
	isb
	bx	lr

	.global arm32cacheflush
arm32cacheflush:
	mov	r0, #0
	mcr	p15, 0, r0, c7, c5, 0	/* ICIALLU */
	dsb
	isb
	bx	lr

	.global arm32mmuenable
arm32mmuenable:
	mrc	p15, 0, r0, c1, c0, 0
	orr	r0, r0, #(1 << 0)	/* M: MMU */
	orr	r0, r0, #(1 << 2)	/* C: data cache */
	orr	r0, r0, #(1 << 11)	/* Z: branch prediction */
	orr	r0, r0, #(1 << 12)	/* I: instruction cache */
	bic	r0, r0, #(1 << 1)	/* A: no alignment faults */
	mcr	p15, 0, r0, c1, c0, 0
	dsb
	isb
	bx	lr

	.global arm32cntfrq
arm32cntfrq:
	mrc	p15, 0, r0, c14, c0, 0
	bx	lr

	.global arm32setcntfrq
arm32setcntfrq:
	mcr	p15, 0, r0, c14, c0, 0
	isb
	bx	lr

	.global arm32setcntvctl
arm32setcntvctl:
	mcr	p15, 0, r0, c14, c3, 1
	isb
	bx	lr

/*
 * Performance monitor cycle counter (PMCCNTR).  Unlike every SoC clock
 * on this board, it is driven by the core's own clock, so it advances
 * whenever instructions execute.  PMCR: c9,c12,0 (bit 0 E enable,
 * bit 1 P reset event counters, bit 2 C reset cycle counter, bit 3 D
 * divide by 64, bits 24-31 implementer/version).  PMCNTENSET: c9,c12,1
 * (bit 31 enables the cycle counter).
 */
/*
 * void arm32cacheclean(void *va, u32 bytes)
 *
 * Clean the D-cache lines covering [va, va+bytes) to the point of
 * coherency (DCCMVAC).  Page tables are written through the write-back
 * cache; the table walker reads physical memory, so they must be
 * cleaned before TTBR0 is loaded, or it walks stale entries.  QEMU does
 * not model caches, which is why virt never noticed.
 */
	.global arm32cacheclean
arm32cacheclean:
	bic	r0, r0, #31		/* 32-byte stride: safe for 32 and 64 */
	add	r1, r1, r0
1:	mcr	p15, 0, r0, c7, c10, 1	/* DCCMVAC: clean line to PoC by MVA */
	add	r0, r0, #32
	cmp	r0, r1
	blo	1b
	dsb
	bx	lr

/*
 * void arm32cacheinval(void *va, u32 bytes)
 *
 * Invalidate the D-cache lines covering [va, va+bytes) by MVA
 * (DCIMVAC).  On the Cortex-A7 the L1 D-cache is VIPT aliasing for 4 KiB
 * pages: the user mapping's line is a different set from the kernel
 * KADDR alias.  After the kernel alias is cleaned to PoC, invalidating
 * the user alias discards the stale line so the user reads the new page.
 * QEMU does not model caches; virt cannot show this.
 */
	.global arm32cacheinval
arm32cacheinval:
	bic	r0, r0, #31
	add	r1, r1, r0
1:	mcr	p15, 0, r0, c7, c6, 1	/* DCIMVAC: invalidate line by MVA */
	add	r0, r0, #32
	cmp	r0, r1
	blo	1b
	dsb
	bx	lr

	.global arm32sp
arm32sp:
	mov	r0, sp
	bx	lr

	.global arm32lr
arm32lr:
	mov	r0, lr
	bx	lr

	.global arm32spsr
arm32spsr:
	mrs	r0, spsr
	bx	lr

	.global arm32ifar
arm32ifar:
	mrc	p15, 0, r0, c6, c0, 2
	bx	lr

	.global arm32pmcread
arm32pmcread:
	mrc	p15, 0, r0, c9, c13, 0
	bx	lr

	.global arm32pmcrread
arm32pmcrread:
	mrc	p15, 0, r0, c9, c12, 0
	bx	lr

	.global arm32pmcctl
arm32pmcctl:
	mcr	p15, 0, r0, c9, c12, 0
	isb
	bx	lr

	.global arm32pmcntenset
arm32pmcntenset:
	mcr	p15, 0, r0, c9, c12, 1
	isb
	bx	lr

/*
 * u64 __aeabi_uldivmod(u64 n, u64 d)
 *
 * A 16-byte struct return is passed back through a hidden pointer, not in
 * r0-r3, so the compiler's C version cannot match the EABI.  Returning
 * r0:r1 = quotient and r2:r3 = remainder has to be done in assembly.
 * Restoring division, 64 iterations, quotient built by shifting.
 */
	.global __aeabi_uldivmod
__aeabi_uldivmod:
	push	{r4-r11, lr}
	mov	r4, r0			/* n lo */
	mov	r5, r1			/* n hi */
	mov	r6, r2			/* d lo */
	mov	r7, r3			/* d hi */
	mov	r8, #0			/* q lo */
	mov	r9, #0			/* q hi */
	mov	r10, #0			/* r lo */
	mov	r11, #0			/* r hi */
	mov	r12, #64
1:	movs	r8, r8, lsl #1
	adcs	r9, r9, r9		/* q <<= 1 */
	movs	r4, r4, lsl #1
	adcs	r5, r5, r5		/* n <<= 1, C = next bit */
	adcs	r10, r10, r10
	adc	r11, r11, r11		/* r = (r << 1) | bit */
	cmp	r11, r7
	bhi	2f
	blo	3f
	cmp	r10, r6
	blo	3f
2:	subs	r10, r10, r6
	sbc	r11, r11, r7
	orr	r8, r8, #1
3:	subs	r12, r12, #1
	bne	1b
	mov	r0, r8
	mov	r1, r9
	mov	r2, r10
	mov	r3, r11
	pop	{r4-r11, pc}

/*
 * i64 __aeabi_ldivmod(i64 n, i64 d)
 *
 * Signed wrapper around the unsigned routine: take absolute values,
 * divide, then apply the signs (quotient negative when the signs differ,
 * remainder negative when the dividend was).
 */
	.global __aeabi_ldivmod
__aeabi_ldivmod:
	push	{r4-r11, lr}
	mov	r4, r0			/* n */
	mov	r5, r1
	mov	r6, r2			/* d */
	mov	r7, r3
	mov	r8, #0			/* quotient negative */
	mov	r9, #0			/* remainder negative */
	cmp	r5, #0
	bge	1f
	mvn	r8, r8
	mov	r9, r8
	rsbs	r4, r4, #0
	rsc	r5, r5, #0
1:	cmp	r7, #0
	bge	2f
	mvn	r8, r8
	rsbs	r6, r6, #0
	rsc	r7, r7, #0
2:	mov	r0, r4
	mov	r1, r5
	mov	r2, r6
	mov	r3, r7
	bl	__aeabi_uldivmod
	cmp	r9, #0
	beq	3f
	rsbs	r2, r2, #0
	rsc	r3, r3, #0
3:	cmp	r8, #0
	beq	4f
	rsbs	r0, r0, #0
	rsc	r1, r1, #0
4:	pop	{r4-r11, pc}

	.global arm32cntvtval
arm32cntvtval:
	mrc	p15, 0, r0, c14, c3, 0
	bx	lr

	.global arm32cntvct
arm32cntvct:
	mrrc	p15, 0, r0, r1, c14	/* CNTVCT, 64-bit */
	bx	lr

	.global arm32cntvctl
arm32cntvctl:
	mrc	p15, 0, r0, c14, c3, 1
	bx	lr

	.global arm32setcntvtval
arm32setcntvtval:
	mcr	p15, 0, r0, c14, c3, 0
	isb
	bx	lr

	.global arm32id
arm32id:
	mrc	p15, 0, r0, c0, c0, 0
	bx	lr

	.global arm32dfar
arm32dfar:
	mrc	p15, 0, r0, c6, c0, 0
	bx	lr

	.global arm32dfsr
arm32dfsr:
	mrc	p15, 0, r0, c5, c0, 0
	bx	lr

	.section .bss.stack, "aw", %nobits
	.balign 16
	.skip 32768
_boot_stack_top:
	.skip 4096
_irq_stack_top:
	.skip 4096
_abort_stack_top:
	.skip 4096
_und_stack_top:
	.skip 4096
_fiq_stack_top:
