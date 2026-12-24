; ap_start.asm — Uyandırılan çekirdeğin ilk komutları (x86_64)
;
; Her x86 çekirdeği, 1978'deki 8086 gibi 16 bit "gerçek kip"te uyanır ve yalnızca ilk
; 1 MiB'ı görebilir. Bu parça oraya kopyalanır (smp.c); çekirdeği tek hamlede 64 bit
; moda geçirip çekirdeğin (kernel) içindeki ap_long'a atlar.
; Kaynak: Intel SDM Cilt 3A, 9.4 (çok çekirdekli açılış) ve 10.8.5 (64 bit moda geçiş).

global ap_trampoline, ap_trampoline_end
global ap_settings, ap_stack, ap_index
extern ap_main

section .text
bits 16
ap_trampoline:
    cli
    cld
    mov ax, cs                      ; CS = kopyalandığımız sayfa / 16
    mov ds, ax
    mov si, ap_settings - ap_trampoline
    mov eax, [si + 0]
    mov cr4, eax                    ; PAE: 64 bit sayfa tabloları
    mov eax, [si + 4]
    mov cr3, eax                    ; Ana çekirdeğin sayfa tabloları
    mov ecx, 0xC0000080             ; EFER
    mov eax, [si + 8]
    xor edx, edx
    wrmsr                           ; LME: "sayfalama açılınca 64 bit moda geç"
    o32 lgdt [si + 16]              ; Kendi GDT'miz (gdt.c)
    mov eax, [si + 12]
    mov cr0, eax                    ; Korumalı kip + sayfalama aynı anda
    jmp dword 0x08:ap_long          ; 0x08 = 64 bit kod seçicisi

align 8
; smp.c kopyada doldurur: CR4, CR3, EFER, CR0 (4'er bayt), sonra GDT'nin yeri (10 bayt)
ap_settings:
    times 32 db 0
ap_trampoline_end:

bits 64
ap_long:
    mov ax, 0x10                    ; Veri seçicisi
    mov ds, ax
    mov es, ax
    mov ss, ax
    xor eax, eax
    mov fs, ax
    mov gs, ax
    mov rsp, [rel ap_stack]         ; Her çekirdeğin kendi yığını var
    xor ebp, ebp
    mov edi, [rel ap_index]
    call ap_main                    ; Geri dönmez
.halt:
    cli
    hlt
    jmp .halt

section .bss
align 8
ap_stack:   resq 1                  ; Uyandırılan çekirdeğe verilen yığının tepesi
ap_index:   resd 1                  ; ... ve numarası

section .note.GNU-stack noalloc noexec nowrite progbits
