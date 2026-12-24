/*
 * keyboard.h — Mimariden bağımsız klavye katmanı (sahibi: Eylem).
 *
 * İki taraf arasındaki sözleşme:
 *
 *   Efe'nin tarafı (arch/)           Eylem'in tarafı (kernel/input/)
 *   ──────────────────────           ───────────────────────────────
 *   IRQ1 kesmesi ya da yoklama  ──►  keyboard_push_scancode(sc)
 *                                        │  (halka tampona yazar, hemen döner)
 *                                        ▼
 *                                    keyboard_read_event(&ev)  ◄── komut satırı
 *                                        (tuş kodunu Türkçe Q'ya göre çözer)
 *
 * Kesmeler hazır olana kadar (görev E7) baytları keyboard_poll() getirir.
 * E7'den sonra aynı keyboard_push_scancode çağrısı IRQ1'in içinden yapılır;
 * bu dosyada ve keyboard.c'de hiçbir şey değişmez.
 */
#ifndef KERNEL_KEYBOARD_H
#define KERNEL_KEYBOARD_H

#include <stdbool.h>
#include <stdint.h>

/* ---------------- Ham tuş kodları (bu PR'da hazır) ---------------- */

/* Klavye denetleyicisini hazırlar (arch_kbd_init) ve kuyruğu boşaltır.
 * Denetleyici cevap vermezse false döner. */
bool keyboard_init(void);

/* Donanımdan gelen bir tuş kodunu (scancode set 1) kuyruğa ekler.
 * Kesme içinden çağrılabilir: beklemez, bellek ayırmaz, yazı yazmaz.
 * Kuyruk doluysa bayt atılır (keyboard_dropped() sayar). */
void keyboard_push_scancode(uint8_t sc);

/* Kuyruktan en eski tuş kodunu alır. Kuyruk boşsa false döner. */
bool keyboard_pop_scancode(uint8_t *sc);

/* Kuyruk dolduğu için atılan bayt sayısı (hata ayıklama için). */
uint32_t keyboard_dropped(void);

/* Kesmeler gelene kadar: denetleyicide bekleyen baytları kuyruğa aktarır.
 * E7 bitince ana döngüden bu çağrı kaldırılır. */
void keyboard_poll(void);

/* Klavye tanı döngüsü: çözülmüş tuş olaylarını ekrana basar. Geri dönmez. */
_Noreturn void keyboard_scancode_test(void);

/* ---------------- Çözülmüş tuşlar (Y1-Y3, Eylem yazacak) ---------------- */

/* Özel tuşlar. KEY_CHAR ise yazılacak metin key_event.text içindedir. */
enum key_code {
    KEY_NONE = 0,
    KEY_CHAR,           /* Yazılabilir karakter: text = UTF-8 ("a", "ş", "€") */
    KEY_ENTER,
    KEY_BACKSPACE,
    KEY_TAB,
    KEY_ESC,
    KEY_LEFT,
    KEY_RIGHT,
    KEY_UP,
    KEY_DOWN,
    KEY_HOME,
    KEY_END,
    KEY_DELETE,
};

/* key_event.mods bitleri: tuşa basıldığı andaki değiştirici tuşlar */
#define KEYMOD_SHIFT  0x01
#define KEYMOD_CTRL   0x02
#define KEYMOD_ALT    0x04
#define KEYMOD_ALTGR  0x08
#define KEYMOD_CAPS   0x10      /* Caps Lock açık */

struct key_event {
    enum key_code code;
    uint8_t mods;               /* KEYMOD_* */
    uint8_t scancode;           /* Olayı üreten basma baytı (0xE0 öneki hariç) */
    char text[5];               /* KEY_CHAR için UTF-8, en fazla 4 bayt + '\0' */
};

/* Kuyruktaki tuş kodlarını çözer ve bir sonraki tuş olayını *ev'e yazar.
 * Yalnızca BASMA olayları döner; Shift gibi değiştiriciler ve bırakmalar
 * iç durumda tutulur. Olay yoksa false döner, beklemez.
 * Uygulaması: kernel/input/keyboard.c (görev Y1-Y3).  */
bool keyboard_read_event(struct key_event *ev);

#endif /* KERNEL_KEYBOARD_H */
