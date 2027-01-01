/* SysV x86-64: pack groups of four BGRX pixels into 12 RGB bytes. */
.section .rodata
.p2align 4
mask: .byte 2,1,0,6,5,4,10,9,8,14,13,12,128,128,128,128
.text
.globl pack_rgb
.type pack_rgb,@function
pack_rgb:
    movdqa mask(%rip), %xmm1
    test %rdx,%rdx
    jz 2f
1:  movdqu (%rdi),%xmm0
    pshufb %xmm1,%xmm0
    movq %xmm0,(%rsi)
    psrldq $8,%xmm0
    movd %xmm0,8(%rsi)
    add $16,%rdi
    add $12,%rsi
    dec %rdx
    jnz 1b
2:  ret
.size pack_rgb,.-pack_rgb
.section .note.GNU-stack,"",@progbits
