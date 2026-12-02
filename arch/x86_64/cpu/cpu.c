/*
 * cpu.c — kernel/include/arch.h arayüzünün x86_64 uygulaması (seri port ve klavye hariç).
 */
#include <stdint.h>
#include "arch.h"
#include "x86_64.h"

void arch_early_init(void)
{
    serial_init();
}

_Noreturn void arch_halt(void)
{
    /* cli: kesmeleri kapat, hlt: bir sonraki kesmeye kadar uyu. Kesmeler
     * kapalı olsa da NMI işlemciyi uyandırabilir; döngü onu tekrar uyutur. */
    for (;;)
        __asm__ volatile ("cli; hlt");
}

void arch_interrupts_init(void)
{
    /* Görev E1-E7 burayı dolduracak, sırayla:
     *   gdt_init();   E1: kendi GDT'miz ve TSS
     *   idt_init();   E2: 32 işlemci istisnası
     *   pic_init();   E4: IRQ'lar 32-47'ye, hepsi maskeli
     *   pit_init();   E5: 100 Hz zamanlayıcı
     *   sti           E7: kesmeleri aç
     * Şimdilik hiçbir şey yapmıyor: kesmeler entry.asm'deki cli ile kapalı. */
}

/* RFLAGS'ın 9. biti (IF): 1 ise kesmeler açık. */
#define RFLAGS_IF (1ull << 9)

void arch_wait_for_interrupt(void)
{
    uint64_t rflags;
    __asm__ volatile ("pushfq; pop %0" : "=r"(rflags));

    if (rflags & RFLAGS_IF)
        /* Kesmeler açık: bir sonraki kesmeye (tuş, zamanlayıcı) kadar uyu. */
        __asm__ volatile ("hlt");
    else
        /* Kesmeler kapalı: hlt'de uyursak bizi hiçbir şey uyandıramaz.
         * pause, işlemciye "bekleme döngüsündeyim" ipucu veren kısa bir komut. */
        __asm__ volatile ("pause");
}
