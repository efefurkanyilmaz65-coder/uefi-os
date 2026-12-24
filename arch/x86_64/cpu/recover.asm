; recover.asm — Kurtarma noktası (x86_64)
;
; Neden assembly? C'de yazılınca GCC "bu fonksiyon hata yapıp geri dönmez" deyip
; kurtarma dalını silebiliyor. Burada iki çıkış da elle yazılı, silinemez.

bits 64
section .text
global recover_call
global recover_landing
extern recover_rsp              ; recover.c: kurtarma noktasındaki yığın, 0 = nokta yok

; bool recover_call(void (*fn)(void *), void *arg)     fn = RDI, arg = RSI
; fn normal dönerse 0, istisna olursa 1 döner.
recover_call:
    push rbp                    ; Hata anında bu register'larda ne olduğu bilinmez;
    push rbx                    ; çağıranın değerlerini yığında saklıyoruz
    push r12
    push r13
    push r14
    push r15
    sub rsp, 8                  ; call'dan önce yığın 16 bayt hizalı olmalı
    mov [rel recover_rsp], rsp      ; Kurtarma noktası hazır
    mov rax, rdi
    mov rdi, rsi
    call rax                    ; Ölüm burada olabilir
    mov qword [rel recover_rsp], 0  ; Sağ çıktı: noktayı kaldır
    xor eax, eax
    jmp leave_call

; İstisna olunca recover_catch kesme çerçevesindeki RIP'i buraya, RSP'yi yukarıda
; saklanan değere çevirir. iretq sonrası işlemci sanki fn dönmüş gibi buradan sürer.
recover_landing:
    cld
    mov eax, 1

leave_call:
    add rsp, 8
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    pop rbp
    ret

section .note.GNU-stack noalloc noexec nowrite progbits
