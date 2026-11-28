; void copy_rect(uint8_t *dst, const uint8_t *src, unsigned int w, unsigned int h);
; Copies a w x h block between two 320-byte-stride images (w >= 1, h <= 255).

	.assume	adl=1

	.section	.text._copy_rect,"ax",@progbits
	.global	_copy_rect
	.type	_copy_rect,@function

_copy_rect:
	ld	iy, 0
	add	iy, sp
	ld	a, (iy + 12)		; h
	or	a, a
	ret	z
	ld	de, (iy + 3)		; dst
	ld	hl, (iy + 6)		; src
.Lrow:
	push	hl
	push	de
	ld	bc, (iy + 9)		; w
	ldir
	ld	bc, 320
	pop	hl			; row start of dst
	add	hl, bc
	ex	de, hl			; de = next dst row
	pop	hl
	add	hl, bc			; hl = next src row
	dec	a
	jr	nz, .Lrow
	ret
