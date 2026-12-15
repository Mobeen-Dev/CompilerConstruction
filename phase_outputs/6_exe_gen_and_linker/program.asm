# =========================================================================================
#                    CITU GNU x86-64 ASSEMBLY (System V AMD64 ABI)
# =========================================================================================
.section .rodata
.FMT_STR:
    .string "%s\n"
.FMT_INT:
    .string "%ld\n"
.FMT_CHAR:
    .string "%c\n"
.FMT_FLT:
    .string "%g\n"
.FMT_SCAN_INT:
    .string "%ld"
.FMT_SCAN_FLT:
    .string "%lf"
.FMT_SCAN_CHAR:
    .string " %c"
.LC_STR_0:
    .string "Sum:"
.LC_STR_1:
    .string "Small"

.section .data

.section .bss

.section .text

.globl main
.type main, @function
main:
    pushq %rbp
    movq %rsp, %rbp
    subq $64, %rsp
    movabsq $1, %rax
    cltq
    movq %rax, -8(%rbp)
    movabsq $0, %rax
    cltq
    movq %rax, -16(%rbp)
.L_LOOP_START_0:
    movq -8(%rbp), %rax
    movabsq $5, %rcx
    cmpq %rcx, %rax
    setle %al
    movzbq %al, %rax
    cltq
    movq %rax, -40(%rbp)
    movq -40(%rbp), %rax
    testq %rax, %rax
    je .L_LOOP_END_1
    movq -8(%rbp), %rax
    movq -8(%rbp), %rcx
    addq %rcx, %rax
    cltq
    movq %rax, -48(%rbp)
    movq -48(%rbp), %rax
    movabsq $5, %rcx
    addq %rcx, %rax
    cltq
    movq %rax, -32(%rbp)
    movq -16(%rbp), %rax
    movq -32(%rbp), %rcx
    addq %rcx, %rax
    cltq
    movq %rax, -16(%rbp)
    movq -8(%rbp), %rax
    movabsq $1, %rcx
    addq %rcx, %rax
    cltq
    movq %rax, -8(%rbp)
    jmp .L_LOOP_START_0
.L_LOOP_END_1:
    movq -16(%rbp), %rax
    movabsq $40, %rcx
    cmpq %rcx, %rax
    setg %al
    movzbq %al, %rax
    cltq
    movq %rax, -56(%rbp)
    movq -56(%rbp), %rax
    testq %rax, %rax
    je .L_ELSE_2
    leaq .FMT_STR(%rip), %rdi
    leaq .LC_STR_0(%rip), %rsi
    xorl %eax, %eax
    call printf@PLT
    movq -16(%rbp), %rsi
    leaq .FMT_INT(%rip), %rdi
    xorl %eax, %eax
    call printf@PLT
    jmp .L_IF_END_3
.L_ELSE_2:
    leaq .FMT_STR(%rip), %rdi
    leaq .LC_STR_1(%rip), %rsi
    xorl %eax, %eax
    call printf@PLT
.L_IF_END_3:
    movabsq $0, %rax
    jmp .L_EPILOGUE_main
.L_EPILOGUE_main:
    movq %rbp, %rsp
    popq %rbp
    ret

.section .note.GNU-stack,"",@progbits
