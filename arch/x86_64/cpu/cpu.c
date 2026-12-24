/*
 * cpu.c — kernel/include/arch.h arayüzünün x86_64 uygulaması (seri port ve klavye hariç).
 */
#include <stdint.h>
#include "arch.h"
#include "kprintf.h"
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
    /* Sıra önemli: IDT girdileri GDT'deki kod seçicisini (0x08) gösteriyor ve #DF
     * girdisi TSS'teki IST yığınını kullanıyor. Önce GDT + TSS, sonra IDT. */
    gdt_init();     /* E1: kendi GDT'miz ve TSS */
    idt_init();     /* E2: 32 işlemci istisnası */
    pic_init();     /* E4: IRQ'lar 32-47'ye, hepsi maskeli */
    if (!pit_start())   /* E5: 100 Hz zamanlayıcı; kesmeleri de açar (sti) */
        kprintf("PIT kesme üretmiyor: zamanlayıcı yok, klavye yoklamayla okunacak\n");
}

void arch_wait_for_interrupt(void)
{
    if (interrupts_enabled())
        /* Kesmeler açık: bir sonraki kesmeye (tuş, zamanlayıcı) kadar uyu. */
        __asm__ volatile ("hlt");
    else
        /* Kesmeler kapalı: hlt'de uyursak bizi hiçbir şey uyandıramaz.
         * pause, işlemciye "bekleme döngüsündeyim" ipucu veren kısa bir komut. */
        __asm__ volatile ("pause");
}

static void cpuid(uint32_t leaf, uint32_t r[4])
{
    __asm__ volatile ("cpuid" : "=a"(r[0]), "=b"(r[1]), "=c"(r[2]), "=d"(r[3]) : "a"(leaf), "c"(0));
}

const char *arch_machine_name(void)
{
    uint32_t r[4];
    cpuid(1, r);
    if (!(r[2] & (1u << 31)))               /* Sanal makineler bu biti 1 yapar */
        return "gerçek bilgisayar";
    cpuid(0x40000000, r);                   /* Sanallaştırıcının imzası EBX'te başlar */
    if (r[1] == 0x54474354)                 /* "TCGT" */
        return "QEMU, yazılım emülasyonu (TCG)";
    if (r[1] == 0x4B4D564B)                 /* "KVMK" */
        return "QEMU, donanım hızlandırmalı (KVM)";
    return "sanal makine";
}
