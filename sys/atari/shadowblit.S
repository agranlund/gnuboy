// blit to vram from shadowbuffer
// optionally compare against prev frame or comparebuf

#if defined(__m68k__) && !defined(__mcoldfire__)

#define CAT2(p, x)	p##x
#define CAT(p, x)	CAT2(p, x)
#define SYM(x)		CAT(__USER_LABEL_PREFIX__, x)

#define FLAG_READ	0
#define FLAG_WRITE	1

	.text
    .even

// d0 changed flag     a0 src
// d1 inner count      a1 old
// d2 src long         a2 dst_pitch - src_pitch
// d3 longs-1          a3 src_pitch - width
// d4 dst - src
// d5 scratch
// d7 lines-1

.macro COMPARE store
1:	move.w	%d3,%d1
2:	move.l	(%a0)+,%d2
	cmp.l	(%a1)+,%d2
	bne.s	3f
	dbra	%d1,2b
	bra.s	6f
3:	move.l	-4(%a1),%d5
	.if \store
	move.l	%d2,-4(%a1)             /* update old */
	.endif
	moveq	#1,%d0
	eor.l	%d2,%d5
	tst.w	%d5
	beq.s	5f			            /* low word unchanged */
	swap	%d5
	tst.w	%d5
	beq.s	4f			            /* high word unchanged */
	move.l	%d2,-4(%a0,%d4.l)       /* write long */
	dbra	%d1,2b
	bra.s	6f
4:	move.w	%d2,-2(%a0,%d4.l)       /* write low word */
	dbra	%d1,2b
	bra.s	6f
5:	swap	%d2
	move.w	%d2,-4(%a0,%d4.l)       /* write high word */
	dbra	%d1,2b
6:	adda.l	%a3,%a0
	adda.l	%a3,%a1
	add.l	%a2,%d4
	dbra	%d7,1b
.endm

	.globl	SYM(shadowblit)
SYM(shadowblit):
	movem.l	%d2-%d5/%d7/%a2-%a3,-(%sp)
	move.l	32(%sp),%d4		/* dst */
	move.l	36(%sp),%a0		/* src */
	move.l	40(%sp),%a1		/* old */
	move.l	44(%sp),%d3		/* width (bytes) */
	move.l	48(%sp),%d7		/* height */
	move.l	52(%sp),%a3		/* src_pitch */
	move.l	56(%sp),%a2		/* dst_pitch */
	move.l	60(%sp),%d1		/* flags */
	moveq	#0,%d0
	sub.l	%a0,%d4
	suba.l	%a3,%a2
	suba.l	%d3,%a3
	lsr.l	#2,%d3
	subq.l	#1,%d3
	bmi     .done
	subq.l	#1,%d7
	bmi     .done

	tst.l	40(%sp)             // old == null?
	beq	    .copy_leave_old
	btst	#FLAG_READ,%d1      // read from old?
	beq	    .skip_compare
	btst	#FLAG_WRITE,%d1     // write to old?
	beq	    .compare_leave_old
	COMPARE	1
	bra     .done

.compare_leave_old:
	COMPARE	0
	bra     .done

.skip_compare:
	btst	#FLAG_WRITE,%d1
	beq     .copy_leave_old

.copy_write_old:
	moveq	#1,%d0
	move.l	%a2,%d5
	add.l	%a3,%d5             // d5 = dst_pitch - width
	lea	    (%a0,%d4.l),%a2     // a2 = dst
1:	move.w	%d3,%d1
2:	move.l	(%a0)+,%d2
	move.l	%d2,(%a2)+          // update dst
	move.l	%d2,(%a1)+          // update old
	dbra	%d1,2b
	adda.l	%a3,%a0
	adda.l	%a3,%a1
	adda.l	%d5,%a2
	dbra	%d7,1b
	bra     .done

.copy_leave_old:
	moveq	#1,%d0
	move.l	%a2,%d5
	add.l	%a3,%d5
	lea	    (%a0,%d4.l),%a2     // a2 = dst
1:	move.w	%d3,%d1
2:	move.l	(%a0)+,(%a2)+       // update dst
	dbra	%d1,2b
	adda.l	%a3,%a0
	adda.l	%d5,%a2
	dbra	%d7,1b

.done:
	movem.l	(%sp)+,%d2-%d5/%d7/%a2-%a3
	rts

#endif
