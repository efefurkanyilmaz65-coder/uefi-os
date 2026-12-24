/*
 * timer.c — Tik sayacı (mimariden bağımsız).
 *
 * Donanıma dokunmaz: tikleri arch/ katmanındaki zamanlayıcı sürücüsü
 * (E5: arch/x86_64/drivers/pit.c) timer_tick() ile bildirir.
 */
#include <stdint.h>
#include "arch.h"
#include "fbcon.h"
#include "timer.h"

/* Kesme içinde artırılıp ana döngüde okunduğu için volatile.
 * x86_64'te hizalı 64 bitlik okuma/yazma tek komuttur, yarım okunmaz. */
static volatile uint64_t ticks;
static volatile uint32_t hz;

void timer_set_hz(uint32_t new_hz)
{
    hz = new_hz;
}

void timer_tick(void)
{
    ticks++;
    if (hz && ticks % (hz / 2) == 0)    /* Yarım saniyede bir */
        fbcon_cursor_blink();
}

uint64_t timer_ticks(void)
{
    return ticks;
}

uint32_t timer_hz(void)
{
    return hz;
}

uint64_t timer_uptime_ms(void)
{
    uint32_t h = hz;
    return h ? ticks * 1000 / h : 0;
}

void timer_sleep_ms(uint32_t ms)
{
    uint32_t h = hz;
    if (h == 0)
        return;                     /* Zamanlayıcı yok: bekleyemeyiz */

    /* Yukarı yuvarla: 15 ms istenip tik 10 ms ise 2 tik bekle. +1: içinde
     * bulunduğumuz tik zaten yarı geçmiş olabilir, en az ms kadar bekleyelim. */
    uint64_t wait = ((uint64_t)ms * h + 999) / 1000 + 1;
    uint64_t end = ticks + wait;
    while (ticks < end)
        arch_wait_for_interrupt();
}
