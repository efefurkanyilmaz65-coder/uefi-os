/*
 * pit.c — PIT (8254) kanal 0: saniyede 100 kez IRQ0.
 *
 * PIT saniyede 1.193.182 kez sayan bir yongadır. Ona bir "bölen" veririz; her
 * o kadar sayımda bir IRQ0 kaldırır. 1193182 / 100 = 11932 → 10 ms'de bir kesme.
 * Kanal 2 hoparlöre ve TSC ölçümüne aittir (pcspk.c, tsc.c), ona dokunulmaz.
 *
 * Kaynak: OSDev Wiki "Programmable Interval Timer".
 */
#include <stdbool.h>
#include <stdint.h>
#include "timer.h"
#include "x86_64.h"

#define PIT_INPUT_HZ     1193182u
#define TICK_HZ          100u
#define PIT_CH0_DATA     0x40
#define PIT_COMMAND      0x43
#define PIT_CH0_PERIODIC 0x34       /* Kanal 0, düşük+yüksek bayt, mod 2 (periyodik) */
#define IRQ_TIMER        0

bool pit_start(void)
{
    uint16_t divisor = (uint16_t)((PIT_INPUT_HZ + TICK_HZ / 2) / TICK_HZ);

    outb(PIT_COMMAND, PIT_CH0_PERIODIC);
    outb(PIT_CH0_DATA, divisor & 0xFF);
    outb(PIT_CH0_DATA, divisor >> 8);
    irq_register(IRQ_TIMER, timer_tick);
    irq_unmask(IRQ_TIMER);

    /* Kesmeleri aç ve gerçekten tik geliyor mu diye bak. Bazı yeni bilgisayarlarda
     * eski PIT kapalı olabiliyor; o zaman hlt ile uyursak hiç uyanamayız. Port
     * okuması yaklaşık 1 mikrosaniye sürer, yani en çok 1 saniye kadar bekleriz. */
    __asm__ volatile ("sti");
    for (uint32_t i = 0; i < 1000000 && timer_ticks() < 2; i++)
        (void)inb(PIT_CH0_DATA);

    if (timer_ticks() < 2) {
        __asm__ volatile ("cli");       /* Eski yönteme (yoklama) dön */
        irq_mask(IRQ_TIMER);
        return false;
    }
    timer_set_hz(TICK_HZ);
    return true;
}
