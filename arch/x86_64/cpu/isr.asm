; isr.asm — İstisnaların (vektör 0-31) ve donanım kesmelerinin (32-47) giriş kodları (x86_64)
;
; Bir istisna olduğunda işlemci şunu yapar (Intel SDM 3A, 6.14):
;   1) Gerekirse yığını değiştirir (IST), yığını 16 bayta hizalar
;   2) Yığına SS, RSP, RFLAGS, CS, RIP iter (40 bayt)
;   3) BAZI istisnalarda bir de hata kodu iter (8, 10-14, 17, 21, 29, 30)
;   4) IDT'deki adrese atlar
;
; Her vektör için kısa bir giriş kodu (isr_N) var. Görevi yığını HER vektörde aynı
; biçime getirmek: hata kodu koymayan istisnalar için sahte bir 0 iter, sonra vektör
; numarasını iter ve hepsi tek bir ortak koda (isr_common) atlar. Böylece C tarafı
; tek bir yapı (struct interrupt_frame, x86_64.h) görür.

bits 64

section .text
extern interrupt_dispatch
global isr_table
global isr_apic_spurious

; Hata kodu KOYMAYAN istisna: önce sahte hata kodu 0, sonra vektör no.
%macro ISR_NO_ERR 1
isr_%1:
    push qword 0
    push qword %1
    jmp isr_common
%endmacro

; İşlemcinin hata kodunu kendisinin ittiği istisna: yalnızca vektör no.
%macro ISR_ERR 1
isr_%1:
    push qword %1
    jmp isr_common
%endmacro

ISR_NO_ERR 0    ; #DE  Sıfıra bölme
ISR_NO_ERR 1    ; #DB  Hata ayıklama
ISR_NO_ERR 2    ;      NMI
ISR_NO_ERR 3    ; #BP  Kesme noktası (int3)
ISR_NO_ERR 4    ; #OF  Taşma
ISR_NO_ERR 5    ; #BR  Sınır aşımı
ISR_NO_ERR 6    ; #UD  Geçersiz komut
ISR_NO_ERR 7    ; #NM  FPU yok
ISR_ERR    8    ; #DF  Çift hata (hata kodu her zaman 0)
ISR_NO_ERR 9    ;      (eski, kullanılmıyor)
ISR_ERR    10   ; #TS  Geçersiz TSS
ISR_ERR    11   ; #NP  Segment yok
ISR_ERR    12   ; #SS  Yığın segmenti hatası
ISR_ERR    13   ; #GP  Genel koruma hatası
ISR_ERR    14   ; #PF  Sayfa hatası
ISR_NO_ERR 15   ;      (ayrılmış)
ISR_NO_ERR 16   ; #MF  x87 kayan nokta hatası
ISR_ERR    17   ; #AC  Hizalama denetimi
ISR_NO_ERR 18   ; #MC  Makine denetimi
ISR_NO_ERR 19   ; #XM  SIMD kayan nokta hatası
ISR_NO_ERR 20   ; #VE  Sanallaştırma
ISR_ERR    21   ; #CP  Denetim akışı koruması
ISR_NO_ERR 22
ISR_NO_ERR 23
ISR_NO_ERR 24
ISR_NO_ERR 25
ISR_NO_ERR 26
ISR_NO_ERR 27
ISR_NO_ERR 28
ISR_ERR    29   ; #VC
ISR_ERR    30   ; #SX
ISR_NO_ERR 31

; IRQ 0-15 (PIC, vektör 32-47). Donanım kesmeleri hata kodu itmez.
%assign i 32
%rep 16
ISR_NO_ERR i
%assign i i+1
%endrep

; Yerel APIC'in sahte kesmesi: kural gereği hiçbir şey yapmadan ve EOI vermeden dönülür.
isr_apic_spurious:
    iretq

; Ortak kod. Buraya gelindiğinde yığın (yukarıdan aşağıya):
;   SS, RSP, RFLAGS, CS, RIP, hata kodu, vektör   = 56 bayt
; İşlemci yığını 16 bayta hizalayıp başladığı için RSP şu an 16'ya göre 8 kaymış.
; 15 register daha (120 bayt) itince toplam 176 bayt olur: RSP yeniden 16 bayt
; hizalı olur. System V ABI, call komutundan önce bu hizalamayı ister.
isr_common:
    push rax
    push rbx
    push rcx
    push rdx
    push rsi
    push rdi
    push rbp
    push r8
    push r9
    push r10
    push r11
    push r12
    push r13
    push r14
    push r15

    cld                         ; ABI: C fonksiyonuna girerken yön bayrağı 0 olmalı
    mov rdi, rsp                ; 1. argüman: struct interrupt_frame * (yığının tepesi)
    call interrupt_dispatch     ; Kurtarılamayan istisnada geri dönmez

    ; Buraya donanım kesmelerinde ve kurtarılabilen istisnalarda (int3) dönülür.
    pop r15
    pop r14
    pop r13
    pop r12
    pop r11
    pop r10
    pop r9
    pop r8
    pop rbp
    pop rdi
    pop rsi
    pop rdx
    pop rcx
    pop rbx
    pop rax
    add rsp, 16                 ; Vektör numarası ve hata kodunu at
    iretq                       ; RIP, CS, RFLAGS, RSP, SS geri yüklenir

; idt.c bu tablodan her vektörün giriş adresini alır.
section .rodata
align 8
isr_table:
%assign i 0
%rep 48
    dq isr_ %+ i
%assign i i+1
%endrep

section .note.GNU-stack noalloc noexec nowrite progbits
