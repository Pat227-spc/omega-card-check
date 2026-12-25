@ fast.s: the loops that touch every byte of 32 MB, in ARM code from the console's fast memory
	.section .iwram, "ax", %progbits
	.arm
	.align	2
@ void mem_fill(vu32 *p, u32 words, u32 v, u32 step) : p[i] = v + i * step; words a multiple of 8
	.global	mem_fill
	.type	mem_fill, %function
mem_fill:
	stmfd	sp!, {r4-r11}
	mov	r4, r2
	add	r5, r4, r3
	add	r6, r5, r3
	add	r7, r6, r3
	add	r8, r7, r3
	add	r9, r8, r3
	add	r10, r9, r3
	add	r11, r10, r3
	mov	r12, r3, lsl #3
1:	stmia	r0!, {r4-r11}
	add	r4, r4, r12
	add	r5, r5, r12
	add	r6, r6, r12
	add	r7, r7, r12
	add	r8, r8, r12
	add	r9, r9, r12
	add	r10, r10, r12
	add	r11, r11, r12
	subs	r1, r1, #8
	bne	1b
	ldmfd	sp!, {r4-r11}
	bx	lr
@ u32 mem_scan(const vu32 *p, u32 words, u32 v, u32 step, u32 *diff) : 0 = all right, else the words left, counted from the first block of 8
@ that holds a wrong one; diff = that block's wrong bits, as the first reading gave them
	.global	mem_scan
	.type	mem_scan, %function
mem_scan:
	stmfd	sp!, {r4-r11, lr}
	ldr	lr, [sp, #36]
1:	ldmia	r0!, {r4-r11}
	eor	r4, r4, r2
	add	r2, r2, r3
	eor	r5, r5, r2
	add	r2, r2, r3
	eor	r6, r6, r2
	add	r2, r2, r3
	eor	r7, r7, r2
	add	r2, r2, r3
	eor	r8, r8, r2
	add	r2, r2, r3
	eor	r9, r9, r2
	add	r2, r2, r3
	eor	r10, r10, r2
	add	r2, r2, r3
	eor	r11, r11, r2
	add	r2, r2, r3
	orr	r12, r4, r5
	orr	r12, r12, r6
	orr	r12, r12, r7
	orr	r12, r12, r8
	orr	r12, r12, r9
	orr	r12, r12, r10
	orrs	r12, r12, r11
	bne	2f
	subs	r1, r1, #8
	bne	1b
	mov	r0, #0
	b	3f
2:	stmia	lr, {r4-r11}
	mov	r0, r1
3:	ldmfd	sp!, {r4-r11, lr}
	bx	lr
@ void start_as_game(void) : what a game start is for the card. The game's page is in and its first instruction jumps to game_resume (measure.c puts it there):
@ the BIOS resets the CPU, fetches from 0x08000000, and we are back. The reset clears 0x03007E00 to 0x03007FFF (the stack's upper end), so that is kept. IME off
	.global	start_as_game
	.type	start_as_game, %function
start_as_game:
	stmfd	sp!, {r4-r11, lr}
	ldr	r0, =game_keep
	str	sp, [r0], #4
	mov	r1, #0x03000000
	add	r1, r1, #0x7E00
	mov	r2, #128
1:	ldr	r3, [r1], #4
	str	r3, [r0], #4
	subs	r2, r2, #1
	bne	1b
	strb	r2, [r1, #-6]		@ 0x03007FFA = 0: start at 0x08000000
	swi	0x000000
	.global	game_resume
	.type	game_resume, %function
game_resume:
	ldr	r0, =game_keep
	ldr	sp, [r0], #4
	mov	r1, #0x03000000
	add	r1, r1, #0x7E00
	mov	r2, #128
1:	ldr	r3, [r0], #4
	str	r3, [r1], #4
	subs	r2, r2, #1
	bne	1b
	ldmfd	sp!, {r4-r11, lr}
	bx	lr
	.pool
	.section .sbss, "aw", %nobits
	.align	2
game_keep:
	.space	516
