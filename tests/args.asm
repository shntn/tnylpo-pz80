; 受け取った引数（0080番地からのコマンド行）をそのまま表示する
	org	0100h
	ld	hl,0080h
	ld	a,(hl)		; 文字数
	or	a
	ret	z
	ld	b,a
loop:	inc	hl
	ld	a,(hl)
	push	hl
	push	bc
	ld	e,a
	ld	c,2		; BDOS 2: 1文字出力
	call	0005h
	pop	bc
	pop	hl
	djnz	loop
	ret
