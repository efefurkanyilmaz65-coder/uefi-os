/*
 * keyboard.c — Klavye katmanı (mimariden bağımsız).
 *
 * Adım 1: Klavyeden gelen ham tuş kodlarını (scancode set 1) ekrana basmak.
 * Ortak arayüz: Donanımdan gelen baytlar önce bir halka tampona (kuyruk)
 * yazılıyor, okuyan taraf oradan alıyor. Böylece baytı kimin getirdiği
 * (yoklama ya da IRQ1 kesmesi) okuyan tarafı ilgilendirmiyor.
 */
#include <stdbool.h>
#include <stdint.h>
#include "arch.h"
#include "keyboard.h"
#include "kprintf.h"

#define SC_EXTENDED 0xE0    /* Sonraki kod "genişletilmiş" tuşa ait (ok, AltGr...) */
#define SC_RELEASE  0x80    /* 7. bit 1 ise tuş bırakıldı */

/* ---------------- Halka tampon (ring buffer) ----------------
 *
 *   buf:  [ . . . a b c . . ]
 *                 ▲     ▲
 *               tail   head      tail = sıradaki okunacak, head = sıradaki yazılacak
 *
 * head == tail ise kuyruk boş. head ile tail serbestçe artar (taşınca
 * 0'a döner); dizideki yer "& (KBD_QUEUE_SIZE - 1)" ile bulunur. Boyut 2'nin
 * kuvveti olduğu için bu, mod almakla aynıdır ama bölme gerektirmez.
 * Dolu kuyrukta head - tail == KBD_QUEUE_SIZE olur.
 *
 * Tek yazan (kesme) ve tek okuyan (ana döngü) olduğu için kilit gerekmez:
 * yazan yalnızca head'i, okuyan yalnızca tail'i değiştirir. volatile,
 * derleyicinin bu değişkenleri register'da tutup kesmenin yazdığını
 * görmemesini engeller.
 */
#define KBD_QUEUE_SIZE 128u   /* 2'nin kuvveti olmalı */

static uint8_t queue[KBD_QUEUE_SIZE];
static volatile uint32_t q_head, q_tail;
static volatile uint32_t q_dropped;

_Static_assert((KBD_QUEUE_SIZE & (KBD_QUEUE_SIZE - 1)) == 0,
               "KBD_QUEUE_SIZE 2'nin kuvveti olmali");

void keyboard_push_scancode(uint8_t sc)
{
    uint32_t head = q_head;
    if (head - q_tail >= KBD_QUEUE_SIZE) {
        q_dropped++;                        /* Dolu: en yeni baytı at */
        return;
    }
    queue[head & (KBD_QUEUE_SIZE - 1)] = sc;
    /* Önce bayt yazılsın, SONRA head ilerlesin. Aksi hâlde okuyan taraf
     * henüz yazılmamış bir baytı okuyabilir. Bu boş asm, derleyicinin bu
     * iki yazmanın sırasını değiştirmesini engeller (x86 sırayı korur). */
    __asm__ volatile ("" ::: "memory");
    q_head = head + 1;
}

bool keyboard_pop_scancode(uint8_t *sc)
{
    uint32_t tail = q_tail;
    if (tail == q_head)
        return false;                       /* Boş */
    *sc = queue[tail & (KBD_QUEUE_SIZE - 1)];
    __asm__ volatile ("" ::: "memory");
    q_tail = tail + 1;
    return true;
}

uint32_t keyboard_dropped(void)
{
    return q_dropped;
}

bool keyboard_init(void)
{
    q_head = q_tail = q_dropped = 0;
    return arch_kbd_init();
}

void keyboard_poll(void)
{
    uint8_t sc;
    while (arch_kbd_poll(&sc))
        keyboard_push_scancode(sc);
}

/* ---------------- Adım 1 testi ---------------- */

_Noreturn void keyboard_scancode_test(void)
{
    if (!keyboard_init()) {
        kprintf("Klavye denetleyicisi cevap vermedi, klavye testi yapilamiyor.\n");
        arch_halt();
    }

    kprintf("\nKlavye testi: QEMU penceresine tiklayip tuslara basin.\n");
    kprintf("Her tus icin basma ve birakma kodu yazilir (ornek: A = 1e / 9e).\n\n");

    bool extended = false;

    for (;;) {
        keyboard_poll();        /* E7'den sonra bu satır kalkacak: baytları IRQ1 getirecek */

        uint8_t sc;
        while (keyboard_pop_scancode(&sc)) {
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

        arch_wait_for_interrupt();  /* Kesmeler açıksa uyu, değilse kısa bekle */
    }
}
