; snapshot.asm — Çekirdeğin yazılabilir belleğini tek hamlede kopyalar (x86_64)
;
; Zorluk: kopyalanan bölgenin içinde şu an kullandığımız YIĞIN da var. C'de bir döngü
; yazsaydık geri yüklerken kendi dönüş adresimizi ezerdik. rep movsb ise yığını hiç
; kullanmaz: kaynak, hedef ve sayaç yalnızca register'larda durur.

bits 64
section .text
global arch_snapshot_save
global arch_snapshot_restore

; bool arch_snapshot_save(void *copy, const void *region, size_t size, uint64_t *saved_rsp)
;                         RDI         RSI                 RDX          RCX
; İki kez döner: kaydederken 0, bir gün arch_snapshot_restore çağrılınca 1.
arch_snapshot_save:
    push rbp                    ; C'nin korunmasını beklediği register'lar
    push rbx
    push r12
    push r13
    push r14
    push r15
    pushfq                      ; Kesmeler açık mıydı?
    cli                         ; Kopya tek bir ana ait olsun, araya kesme girmesin
    cld
    mov [rcx], rsp              ; Dönüşte yığının neresinden devam edilecek
    mov rcx, rdx
    rep movsb                   ; RCX kez: [RDI++] = [RSI++]. Yığın da kopyaya girer.
    xor eax, eax                ; "Şimdi kaydedildi"
resume:
    popfq
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    pop rbp
    ret

; _Noreturn void arch_snapshot_restore(void *region, const void *copy, size_t size, uint64_t rsp)
arch_snapshot_restore:
    cli
    cld
    mov rsp, rcx                ; Artık eski yığının tepesindeyiz (içeriği birazdan gelecek)
    mov rcx, rdx
    rep movsb                   ; Bütün değişkenler ve yığın o ana döner
    mov eax, 1                  ; "Geçmişe dönüldü"
    jmp resume                  ; Kayıt anındaki çağrı şimdi ikinci kez döner

section .note.GNU-stack noalloc noexec nowrite progbits
