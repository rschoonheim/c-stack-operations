push 123
pop
print

push 123
push 456
pop
print ; 456
pop
print ; 123

push 42
call outer
pop
print        ; 42: the caller's stack was preserved
halt

outer:
	push 7
	pop
	call inner
	print    ; 7: the caller's remembered value was preserved
	ret

inner:
	push 99
	pop
	print    ; 99
	push 1   ; discarded by ret
	ret