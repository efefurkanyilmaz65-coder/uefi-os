/*
 * cpu.c — kernel/include/arch.h arayüzünün x86_64 uygulaması (seri port hariç).
 */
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
