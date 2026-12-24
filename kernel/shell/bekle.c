/* bekle.c — timer_sleep_ms'i sınayan komut: istenen süre ile ölçüleni yan yana yazar. */
#include <stdbool.h>
#include <stdint.h>
#include "arch.h"
#include "kprintf.h"
#include "shell.h"
#include "timer.h"

#define MAX_WAIT_MS 60000u

static bool parse_ms(const char *s, uint32_t *out)
{
    uint32_t n = 0;
    if (*s == '\0')
        return false;
    for (; *s; s++) {
        if (*s < '0' || *s > '9')
            return false;
        n = n * 10 + (uint32_t)(*s - '0');
        if (n > MAX_WAIT_MS)
            return false;
    }
    *out = n;
    return true;
}

static void command_bekle(const struct command_args *args)
{
    uint32_t ms;
    if (args->argc != 2 || !parse_ms(args->argv[1], &ms)) {
        kprintf("Kullanım: bekle <milisaniye> (en fazla %u)\n", MAX_WAIT_MS);
        return;
    }
    if (timer_hz() == 0) {
        kprintf("zamanlayıcı yok\n");
        return;
    }
    /* Beklemeyi PIT kesmeleri yapar, süreyi işlemcinin kendi sayacı (TSC) ölçer. */
    uint64_t per_ms = arch_cycles_per_second() / 1000;
    uint64_t start = arch_cycles();
    timer_sleep_ms(ms);
    kprintf("İstenen: %u ms, ölçülen: %llu ms\n", ms,
            (unsigned long long)((arch_cycles() - start) / per_ms));
}

SHELL_COMMAND(bekle, "bekle", command_bekle, "bekle <ms>: işlemciyi uyutur ve geçen süreyi ölçer.");
