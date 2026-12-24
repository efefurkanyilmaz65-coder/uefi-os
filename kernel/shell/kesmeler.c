/* kesmeler.c — Hangi aygıt kaç kez kesme gönderdi? */
#include "arch.h"
#include "kprintf.h"
#include "shell.h"
#include "timer.h"

static void command_kesmeler(const struct command_args *args)
{
    if (args->argc != 1) {
        kprintf("Kullanım: kesmeler\n");
        return;
    }
    if (timer_hz() == 0) {
        kprintf("Kesmeler kapalı: klavye yoklamayla okunuyor.\n");
        return;
    }
    for (int irq = 0; irq < 16; irq++) {
        if (arch_irq_count(irq) == 0)
            continue;
        kprintf("IRQ %2d: %u%s\n", irq, arch_irq_count(irq),
                irq == 0 ? "  (zamanlayıcı)" : irq == 1 ? "  (klavye)" : "");
    }
}

SHELL_COMMAND(kesmeler, "kesmeler", command_kesmeler, "Aygıtların gönderdiği kesmeleri sayar.");
