
.section	__TEXT,__text,regular,pure_instructions

    .p2align 3

    .global _start

_start:
    stp x29, x30, [sp, #-32]!
    mov x29, sp
    adrp x6, scores@PAGE
    add x6, x6, scores@PAGEOFF
    ldr w10, [x6, #4]
    str w10, [sp, #20]
    ldr w0, [sp, #20]
    mov x1, #3
    bl add
    mov w8, w0
    ldr w10, [sp, #16]
    mov w10, w0
    str w10, [sp, #16]
    ldp x29, x30, [sp], #32
    mov w0, #0
    mov x16, #1
    svc #0x80


add:
    stp x29, x30, [sp, #-16]!
    mov x29, sp
    mov w8, w0
    add w8, w8, w1
    mov w0, w8
    ldp x29, x30, [sp], #16
    ret

.section	__TEXT,__const

.section	__TEXT,__cstring,cstring_literals

.section	__DATA,__data

    .p2align 3


scores:
    .long 10

    .long 20

    .long 30
