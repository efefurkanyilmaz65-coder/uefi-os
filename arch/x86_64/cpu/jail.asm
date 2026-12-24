; jail.asm — Halka 3'e geçiş ve geri dönüş (x86_64)

bits 64
section .text
global jail_enter, jail_landing
extern jail_rsp

; void jail_enter(uint64_t rip, uint64_t rsp, uint64_t rflags)
; "Halka 3'e git" diye bir komut yok. Bunun yerine kesmeden dönüyormuş gibi yapıyoruz:
; iretq yığından CS'yi alır, CS'nin alt iki biti 3 ise işlemci kullanıcı kipine geçer.
jail_enter:
    pushfq
    push rbp
    push rbx
    push r12
    push r13
    push r14
    push r15
    mov [rel jail_rsp], rsp     ; Dönüşte yığın burada olacak

    push qword 0x2B             ; SS: kullanıcı verisi (0x28 | 3)
    push rsi                    ; RSP
    push rdx                    ; RFLAGS
    push qword 0x33             ; CS: kullanıcı kodu (0x30 | 3)
    push rdi                    ; RIP
    mov eax, 0x2B
    mov ds, ax
    mov es, ax
    ; Bütün register'lar programın kendi yığınını göstersin. Çekirdekten iz kalmaz.
    mov rax, rsi
    mov rbx, rsi
    mov rcx, rsi
    mov rdx, rsi
    mov rdi, rsi
    mov rbp, rsi
    mov r8, rsi
    mov r9, rsi
    mov r10, rsi
    mov r11, rsi
    mov r12, rsi
    mov r13, rsi
    mov r14, rsi
    mov r15, rsi
    iretq

; Program ölünce jail_interrupt kesme çerçevesini değiştirir ve iretq buraya döner.
jail_landing:
    mov eax, 0x10               ; Program segment register'larını değiştirmiş olabilir
    mov ds, ax
    mov es, ax
    mov ss, ax
    xor eax, eax
    mov fs, ax
    mov gs, ax
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    pop rbp
    popfq
    ret

section .note.GNU-stack noalloc noexec nowrite progbits
