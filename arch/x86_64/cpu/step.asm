; step.asm — Tek adım kipini açıp kapatma (x86_64)
;
; RFLAGS'ın 8. biti TF (Trap Flag). 1 iken işlemci her komuttan sonra kendiliğinden
; #DB istisnası üretir. GDB'nin "stepi" komutu da bu biti kullanır.

bits 64
section .text
global step_call
global step_call_end
global step_sample

; void step_call(void (*fn)(void *), void *arg)     fn = RDI, arg = RSI
step_call:
    push rbp
    mov rbp, rsp
    mov rax, rdi
    mov rdi, rsi
    pushfq
    or qword [rsp], 0x100       ; TF = 1
    popfq                       ; Bundan bir komut sonra ilk #DB gelir
    call rax
    pushfq
    and qword [rsp], ~0x100     ; TF = 0
    popfq
    pop rbp
    ret
step_call_end:

; Tam 22 komut: 1 mov + 10 x (dec, jnz) + 1 ret
step_sample:
    mov ecx, 10
.again:
    dec ecx
    jnz .again
    ret

section .note.GNU-stack noalloc noexec nowrite progbits
