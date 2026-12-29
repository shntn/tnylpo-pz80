; 文字列を表示し、続けて 3、2、1 を表示する
	org	0100h
	ld	de,msg
	ld	c,9		; BDOS 9: 文字列の表示（$ で終わる）
	call	0005h
	ld	b,3
loop:	push	bc
	ld	a,b
	add	a,'0'
	ld	e,a
	ld	c,2		; BDOS 2: 1文字出力
	call	0005h
	pop	bc
	djnz	loop
	ret
msg:	db	"Hello from the die!",13,10,"$"
