segment .headers
    program_entry dw 0x0000 ; offset of first instruction in .text segment

segment .rodata
    var1 db 123, 0
    var2 db 254, 0
    var3 db 42, 0
    var4 db 7, 0
    var5 db 99, 0
    var6 db 1, 0

segment .text
    push var1
    pop
    print

    push var1
    push var2
    pop
    print ; 254
    pop
    print ; 123

    push var3
    call outer
    pop
    print        ; 42: the caller's stack was preserved
    halt

    outer:
        push var4
        pop
        call inner
        print    ; 7: the caller's remembered value was preserved
        ret

    inner:
        push var5
        pop
        print    ; 99
        push var6   ; discarded by ret
        ret