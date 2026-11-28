; Two-edge span rasteriser used by the trapezoid / side-face fills.
;
; void span_fill(const span_t *job);
;
; typedef struct {            offset
;     uint8_t *pb;            0   first row pointer minus SPAN_BIAS
;     int lfx, dl;            3   left edge:  (x + SPAN_BIAS) * 256, per-row delta (16.8)
;     int rfx, dr;            9   right edge: same
;     int clo, chi;           15  inclusive clamp + SPAN_BIAS
;     uint8_t rows;           21  number of rows (1..240)
;     uint8_t c;              22  color
; } span_t;
;
; Per row: fill [max(lx, clo), min(rx, chi)], then lx += dl, rx += dr.
; Constants are patched into the code's immediates (it runs from RAM) and both edges
; live in IX / IY, so the inner loop only touches memory for the row pointer.

	.assume	adl=1

	.section	.text._span_fill,"ax",@progbits
	.global	_span_fill
	.type	_span_fill,@function

_span_fill:
	push	ix
	ld	iy, 0
	add	iy, sp
	ld	ix, (iy + 6)		; job
	ld	hl, (ix + 0)
	ld	(.Lp), hl
	ld	hl, (ix + 6)
	ld	(.Ldl + 1), hl
	ld	hl, (ix + 12)
	ld	(.Ldr + 1), hl
	ld	hl, (ix + 15)
	ld	(.Lclo + 1), hl
	ld	hl, (ix + 18)
	ld	(.Lchi + 1), hl
	ld	(.Lchi2 + 1), hl
	ld	a, (ix + 22)
	ld	(.Lcol + 1), a
	ld	a, (ix + 21)
	ld	(.Lrows), a
	ld	iy, (ix + 9)		; right edge
	ld	ix, (ix + 3)		; left edge
.Lrow:
	; left = max(lx, clo)
	ld	(.Ltl), ix
	ld	hl, (.Ltl + 1)		; integer part (biased, >= 0); byte at .Ltl+3 is 0
.Lclo:
	ld	de, 0
	or	a, a
	sbc	hl, de
	jp	p, .Llx
	ex	de, hl
	jr	.Lleft
.Llx:
	add	hl, de
.Lleft:
	ex	de, hl			; de = left
	; right = min(rx, chi)
	ld	(.Ltr), iy
	ld	hl, (.Ltr + 1)
.Lchi:
	ld	bc, 0
	or	a, a
	sbc	hl, bc
	jp	m, .Lrx
.Lchi2:
	ld	hl, 0
	jr	.Lright
.Lrx:
	add	hl, bc
.Lright:
	or	a, a
	sbc	hl, de			; right - left
	jp	m, .Lnext
	push	hl
	pop	bc			; bc = count - 1
	ld	hl, (.Lp)
	add	hl, de			; row + left
.Lcol:
	ld	(hl), 0
	ld	a, b
	or	a, c
	jr	z, .Lnext
	push	hl
	pop	de
	inc	de
	ldir
.Lnext:
	ld	hl, (.Lp)
	ld	de, 320
	add	hl, de
	ld	(.Lp), hl
.Ldl:
	ld	de, 0
	add	ix, de
.Ldr:
	ld	de, 0
	add	iy, de
	ld	a, (.Lrows)
	dec	a
	ld	(.Lrows), a
	jp	nz, .Lrow
	pop	ix
	ret

	.section	.data._span_fill_vars,"aw",@progbits
.Lp:	.d24	0
.Ltl:	.d24	0
	.db	0
.Ltr:	.d24	0
	.db	0
.Lrows:	.db	0

; void span_fill_fast(const span_t *job);
; Same job, but the caller guarantees both edges stay inside [clo, chi] on every row,
; so the clamps are skipped: about half the per-row cost of span_fill.
	.section	.text._span_fill_fast,"ax",@progbits
	.global	_span_fill_fast
	.type	_span_fill_fast,@function

_span_fill_fast:
	push	ix
	ld	iy, 0
	add	iy, sp
	ld	ix, (iy + 6)		; job
	ld	hl, (ix + 0)
	ld	(.Fp + 1), hl
	ld	hl, (ix + 6)
	ld	(.Fdl + 1), hl
	ld	hl, (ix + 12)
	ld	(.Fdr + 1), hl
	ld	a, (ix + 22)
	ld	(.Fcol + 1), a
	ld	a, (ix + 21)
	ld	(.Frows), a
	ld	iy, (ix + 9)		; right edge
	ld	ix, (ix + 3)		; left edge
.Frow:
	ld	(.Ftl), ix
	ld	de, (.Ftl + 1)		; left (biased)
	ld	(.Ftr), iy
	ld	hl, (.Ftr + 1)		; right (biased)
	or	a, a
	sbc	hl, de			; count - 1
	jr	c, .Fnext
	push	hl
	pop	bc
.Fp:
	ld	hl, 0			; row pointer (patched)
	add	hl, de
.Fcol:
	ld	(hl), 0
	ld	a, b
	or	a, c
	jr	z, .Fnext
	push	hl
	pop	de
	inc	de
	ldir
.Fnext:
	ld	hl, (.Fp + 1)
	ld	de, 320
	add	hl, de
	ld	(.Fp + 1), hl
.Fdl:
	ld	de, 0
	add	ix, de
.Fdr:
	ld	de, 0
	add	iy, de
	ld	hl, .Frows
	dec	(hl)
	jr	nz, .Frow
	pop	ix
	ret

	.section	.data._span_fill_fast_vars,"aw",@progbits
.Ftl:	.d24	0
	.db	0
.Ftr:	.d24	0
	.db	0
.Frows:	.db	0
