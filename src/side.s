; Column rasteriser for train side faces.
;
; void side_fill(const side_t *job);
;
; typedef struct {            offset
;     uint8_t *pcol;          0   vb + first column (row 0)
;     const uint8_t *cls;     3   per-column class 0..2, indexed from the first column
;     int ncols;              6   number of columns (>= 1)
;     int y[5];               9   band boundaries, top to bottom, (y + 2048) * 256 (16.8)
;     int dy[5];              24  per-column deltas (16.8)
;     uint8_t col[3][4];      39  band colours (top to bottom) for each column class
; } side_t;
;
; Bands of colour 0 are left untouched.
; Four bands per column, fully unrolled with absolute addressing: on the CE every code
; byte is fetched from RAM, so loop counters and index-register juggling cost more than
; the pixels of a thin band. Pixels go down a column with ld (hl),a / add hl,de.

	.assume	adl=1

; a = row of boundary k, clamped to 0..240 (rows are biased by 2048 = 0x800, so the
; integer high byte is 8 exactly when the row is in 0..255)
.macro	ROW k
	ld	a, (.Ly + 4 * \k + 2)
	cp	a, 8
	jr	z, 1f
	ld	a, 0
	jr	c, 2f
	ld	a, 240
	jr	2f
1:	ld	a, (.Ly + 4 * \k + 1)
	cp	a, 241
	jr	c, 2f
	ld	a, 240
2:
.endm

; fills band k (rows c .. boundary k+1) with colour (iy + k); c = previous row,
; hl = pointer at row c, de = 320
.macro	BAND k
	ROW	(\k + 1)
	sub	a, c
	jr	z, 9f
	jr	c, 9f
	ld	b, a
	add	a, c
	ld	c, a
	ld	a, (iy + \k)
	or	a, a
	jr	nz, 6f
	; colour 0: leave the band as it is, just move down
8:	add	hl, de
	djnz	8b
	jr	9f
6:	srl	b
	jr	nc, 3f
	ld	(hl), a
	add	hl, de
3:	srl	b
	jr	nc, 4f
	ld	(hl), a
	add	hl, de
	ld	(hl), a
	add	hl, de
4:	inc	b
	dec	b
	jr	z, 9f
5:	ld	(hl), a
	add	hl, de
	ld	(hl), a
	add	hl, de
	ld	(hl), a
	add	hl, de
	ld	(hl), a
	add	hl, de
	djnz	5b
9:
.endm

.macro	ADV k
	ld	hl, (.Ly + 4 * \k)
	ld	de, (.Ldy + 3 * \k)
	add	hl, de
	ld	(.Ly + 4 * \k), hl
.endm

	.section	.text._side_fill,"ax",@progbits
	.global	_side_fill
	.type	_side_fill,@function

_side_fill:
	ld	iy, 0
	add	iy, sp
	ld	iy, (iy + 3)		; job
	ld	hl, (iy + 0)
	ld	(.Lp0), hl
	ld	hl, (iy + 3)
	ld	(.Lcls), hl
	ld	hl, (iy + 6)
	ld	(.Ln), hl
	; boundaries into 4-byte slots (the zero 4th byte keeps (slot + 1..2) clean)
	lea	hl, iy + 9
	ld	de, .Ly
	ld	b, 5
.Lcpy:
	push	bc
	ld	bc, 3
	ldir
	xor	a, a
	ld	(de), a
	inc	de
	pop	bc
	djnz	.Lcpy
	lea	hl, iy + 24
	ld	de, .Ldy
	ld	bc, 15 + 12		; dy[5] then col[3][4]
	ldir

.Lcolumn:
	; colour set of this column's class; class 0 columns are left untouched
	ld	hl, (.Lcls)
	ld	a, (hl)
	inc	hl
	ld	(.Lcls), hl
	add	a, a
	add	a, a
	ld	(.Lsel + 2), a		; patch the lea displacement
	ld	iy, .Lcol
.Lsel:
	lea	iy, iy + 0
	; top boundary -> row pointer
	ROW	0
	ld	c, a			; c = previous boundary row
	ld	hl, 0
	ld	h, a			; y * 256
	ld	de, 0
	ld	e, a
	ex	de, hl
	add	hl, hl
	add	hl, hl
	add	hl, hl
	add	hl, hl
	add	hl, hl
	add	hl, hl			; y * 64
	add	hl, de			; y * 320
	ld	de, (.Lp0)
	add	hl, de
	ld	de, 320
	BAND	0
	BAND	1
	BAND	2
	BAND	3
.Ladv:
	ADV	0
	ADV	1
	ADV	2
	ADV	3
	ADV	4
	ld	hl, (.Lp0)
	inc	hl
	ld	(.Lp0), hl
	ld	hl, (.Ln)
	dec	hl
	ld	(.Ln), hl
	ld	de, 0
	or	a, a
	sbc	hl, de
	jp	nz, .Lcolumn
	ret

	.section	.data._side_fill_vars,"aw",@progbits
.Lp0:	.d24	0
.Lcls:	.d24	0
.Ln:	.d24	0
.Ly:	.ds	20
.Ldy:	.ds	15
.Lcol:	.ds	12

; void side_fill3(const side_t3 *job);
; Same job layout as side_fill except: each step covers 3 columns (dy are per 3 columns,
; cls advances by 3 and is read at the group's middle column) and col is [3][4] 24-bit
; words (the colour repeated 3 times) at offset 39. Pixels are written 3 at a time with
; ld (hl),bc: used for wide (near) faces, where per-column overhead dominated.
	.section	.text._side_fill3,"ax",@progbits
	.global	_side_fill3
	.type	_side_fill3,@function

.macro	BAND3 k
	ROW	(\k + 1)
	ld	ixh, a
	sub	a, ixl
	jr	z, 9f
	jr	c, 9f
	push	af
	ld	a, ixh
	ld	ixl, a			; previous row = this boundary
	pop	af
	ld	bc, (iy + 3 * \k)
	inc	c
	dec	c
	jr	nz, 6f
	; colour 0: leave the band, just move down
8:	add	hl, de
	dec	a
	jr	nz, 8b
	jr	9f
6:	srl	a
	jr	nc, 3f
	ld	(hl), bc
	add	hl, de
3:	srl	a
	jr	nc, 4f
	ld	(hl), bc
	add	hl, de
	ld	(hl), bc
	add	hl, de
4:	or	a, a
	jr	z, 9f
5:	ld	(hl), bc
	add	hl, de
	ld	(hl), bc
	add	hl, de
	ld	(hl), bc
	add	hl, de
	ld	(hl), bc
	add	hl, de
	dec	a
	jr	nz, 5b
9:
.endm

_side_fill3:
	push	ix
	ld	iy, 0
	add	iy, sp
	ld	iy, (iy + 6)		; job
	ld	hl, (iy + 0)
	ld	(.Lp0), hl
	ld	hl, (iy + 3)
	ld	(.Lcls), hl
	ld	hl, (iy + 6)
	ld	(.Ln), hl
	lea	hl, iy + 9
	ld	de, .Ly
	ld	b, 5
.Tcpy:
	push	bc
	ld	bc, 3
	ldir
	xor	a, a
	ld	(de), a
	inc	de
	pop	bc
	djnz	.Tcpy
	lea	hl, iy + 24
	ld	de, .Ldy
	ld	bc, 15
	ldir
	lea	hl, iy + 39
	ld	de, .Tcol
	ld	bc, 36
	ldir

.Tcolumn:
	ld	hl, (.Lcls)
	ld	a, (hl)
	inc	hl
	inc	hl
	inc	hl
	ld	(.Lcls), hl
	ld	c, a
	add	a, a
	add	a, a
	add	a, a
	add	a, c
	add	a, c
	add	a, c
	add	a, c			; class * 12
	ld	(.Tsel + 2), a
	ld	iy, .Tcol
.Tsel:
	lea	iy, iy + 0
	ROW	0
	ld	ixl, a			; previous boundary row
	ld	hl, 0
	ld	h, a
	ld	de, 0
	ld	e, a
	ex	de, hl
	add	hl, hl
	add	hl, hl
	add	hl, hl
	add	hl, hl
	add	hl, hl
	add	hl, hl
	add	hl, de			; y * 320
	ld	de, (.Lp0)
	add	hl, de
	ld	de, 320
	BAND3	0
	BAND3	1
	BAND3	2
	BAND3	3
	ADV	0
	ADV	1
	ADV	2
	ADV	3
	ADV	4
	ld	hl, (.Lp0)
	inc	hl
	inc	hl
	inc	hl
	ld	(.Lp0), hl
	ld	hl, (.Ln)
	dec	hl
	ld	(.Ln), hl
	ld	de, 0
	or	a, a
	sbc	hl, de
	jp	nz, .Tcolumn
	pop	ix
	ret

	.section	.data._side_fill3_vars,"aw",@progbits
.Tcol:	.ds	36
