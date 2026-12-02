; entry.asm — Kernel'in çalışan ilk kodu (x86_64)
;
; Bootloader buraya şu durumda atlar:
;   - 64-bit long mode, sayfalama açık, bellek birebir eşlenmiş (identity map)
;   - RDI = struct boot_info * (System V ABI'de ilk argüman register'ı)
;   - Yığın hâlâ firmware'in yığını (BootServicesData). Kernel o bölgeyi
;     ileride geri kazanacağı için hemen kendi yığınımıza geçiyoruz.
;   - GDT, IDT ve sayfa tabloları da firmware'in (Aşama 5'te kendimizinkini kuracağız).
;
; Görevi: C kodunun beklediği ortamı hazırlamak (yığın, sıfırlanmış .bss,
; temiz flag'ler) ve mimariden bağımsız kernel_main'i çağırmak.

bits 64

section .text
global _start
extern kernel_main
extern __bss_start, __bss_end

_start:
    cli                         ; Kesmeleri kapat: henüz kendi IDT'miz yok
    cld                         ; Yön bayrağı (DF) = 0: ABI bunu ister, rep stos ileri gider

    ; .bss'i sıfırla. C, ilk değeri verilmemiş globallerin 0 olduğunu varsayar.
    ; UEFI bootloader'ımız bunu zaten yapıyor, ama kernel buna güvenmemeli:
    ; ör. Raspberry Pi'de kernel8.img'yi yükleyen firmware .bss'i bilmez.
    ; Yığın da .bss içinde, bu yüzden bu iş yığına geçmeden yapılır
    ; (rep stosq yığın kullanmaz). RDI'yı (boot_info) R12'de saklıyoruz.
    mov r12, rdi
    mov rdi, __bss_start        ; Hedef
    mov rcx, __bss_end
    sub rcx, rdi
    shr rcx, 3                  ; 8 baytlık kelime sayısı (linker.ld 8 bayt hizalar)
    xor eax, eax                ; Yazılacak değer: 0
    rep stosq                   ; RCX kez [RDI] = RAX, RDI += 8
    mov rdi, r12                ; boot_info → kernel_main'in ilk argümanı

    mov rsp, stack_top          ; Kendi yığınımız (.bss içinde, aşağıda)
    xor rbp, rbp                ; Çerçeve zincirinin sonu; GDB backtrace burada durur
    ; ABI kuralı: call'dan önce RSP 16 bayt hizalı olmalı (stack_top öyle).
    call kernel_main

    ; kernel_main geri dönmez (_Noreturn); yine de dönerse işlemciyi durdur.
.halt:
    cli
    hlt
    jmp .halt

section .bss
align 16
stack_bottom:
    resb 16384                  ; 16 KiB yığın. Yığın aşağı doğru büyür.
stack_top:

; Linker'a "bu nesnenin çalıştırılabilir yığın istemediğini" bildirir (uyarıyı susturur).
section .note.GNU-stack noalloc noexec nowrite progbits
