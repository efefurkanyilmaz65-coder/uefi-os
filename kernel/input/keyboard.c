/*
 * keyboard.c — Klavye katmanı (mimariden bağımsız).
 *
 * Adım 1: Klavyeden gelen ham tuş kodlarını (scancode set 1) ekrana basmak.
 * Amaç, donanımla konuşabildiğimizi görmek ve hangi tuşun hangi kodu
 * gönderdiğini kendi gözümüzle doğrulamak. Türkçe Q tablosunu bu çıktıya
 * bakarak yazacağız.
 */
#include <stdbool.h>
#include <stdint.h>
#include "arch.h"
#include "keyboard.h"
#include "kprintf.h"

#define SC_EXTENDED 0xE0    /* Sonraki kod "genişletilmiş" tuşa ait (ok, AltGr...) */
#define SC_RELEASE  0x80    /* 7. bit 1 ise tuş bırakıldı */

_Noreturn void keyboard_scancode_test(void)
{
    if (!arch_kbd_init()) {
        kprintf("Klavye denetleyicisi cevap vermedi, klavye testi yapilamiyor.\n");
        arch_halt();
    }

    kprintf("\nKlavye testi: QEMU penceresine tiklayip tuslara basin.\n");
    kprintf("Her tus icin basma ve birakma kodu yazilir (ornek: A = 1e / 9e).\n\n");

    bool extended = false;

    for (;;) {
        uint8_t sc;
        if (!arch_kbd_poll(&sc))
            continue;   /* Tuş yok, tekrar bak. (Kesme gelince bu döngü hlt ile uyuyacak.) */

        if (sc == SC_EXTENDED) {
            extended = true;    /* Asıl kod bir sonraki baytta gelecek */
            continue;
        }

        const char *prefix = extended ? "e0 " : "";
        extended = false;

        if (sc & SC_RELEASE)
            kprintf("birakildi: %s%02x  (tus %s%02x)\n", prefix, sc, prefix, sc & 0x7F);
        else
            kprintf("basildi  : %s%02x\n", prefix, sc);
    }
}
