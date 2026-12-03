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

/* ---------------- Değiştirici tuşlar (Y1) ----------------
 *
 * Shift, Ctrl, Alt gibi tuşlar tek başına bir şey yazmaz; basılı olup
 * olmadıkları diğer tuşların anlamını değiştirir. Durumlarını burada tutuyoruz.
 * Sol ve sağ ayrı tutulur: ikisi birden basılıyken biri bırakılırsa
 * Shift hâlâ basılı sayılmalı.
 */
static bool lshift, rshift;     /* Sol Shift 2a, sağ Shift 36 */
static bool lctrl, rctrl;       /* Sol Ctrl 1d, sağ Ctrl e0 1d */
static bool alt, altgr;         /* Alt 38, AltGr e0 38 */
static bool caps;               /* Caps Lock 3a: her basışta açılıp kapanır */

/* Gelen tuş bir değiştiriciyse durumunu günceller ve true döner.
 * Değiştirici değilse hiçbir şeye dokunmaz, false döner.
 *   key     : 0x80 biti silinmiş tuş kodu (2a, 1d ...)
 *   ext     : önünde e0 öneki var mı
 *   release : tuş bırakıldı mı */
static bool update_modifiers(uint8_t key, bool ext, bool release)
{
    bool down = !release;

    switch (key) {
    case 0x2A:                  /* Sol Shift */
        if (ext) return true;   /* e0 2a: ok tuşlarının gönderdiği sahte Shift, yok say */
        lshift = down;
        return true;
    case 0x36:                  /* Sağ Shift */
        if (ext) return true;
        rshift = down;
        return true;
    case 0x1D:                  /* Ctrl: e0 varsa sağ, yoksa sol */
        if (ext) rctrl = down; else lctrl = down;
        return true;
    case 0x38:                  /* e0 varsa AltGr, yoksa Alt */
        if (ext) altgr = down; else alt = down;
        return true;
    case 0x3A:                  /* Caps Lock: basılı tutmak değil, aç/kapa */
        if (down) caps = !caps;
        return true;
    default:
        return false;           /* Değiştirici değil */
    }
}

/* Şu anki durumu keyboard.h'deki KEYMOD_* bitlerine çevirir. */
static uint8_t current_mods(void)
{
    uint8_t m = 0;
    if (lshift || rshift) m |= KEYMOD_SHIFT;
    if (lctrl || rctrl)   m |= KEYMOD_CTRL;
    if (alt)              m |= KEYMOD_ALT;
    if (altgr)            m |= KEYMOD_ALTGR;
    if (caps)             m |= KEYMOD_CAPS;
    return m;
}

/* ---------------- Türkçe Q tabloları (Y2) ----------------
 *
 * Tuş kodu (scancode) → yazılacak metin. Kodlar tuşun klavyedeki YERİNE göre
 * gelir; aynı yerdeki tuş ABD klavyesinde ';', Türkçe Q'da 'ş' yazar. Bu
 * tablolar o yerleri Türkçe Q harflerine bağlıyor (değerler adım 1'de
 * ekranda ölçtüğümüz kodlar, bkz. docs/ADIM1_KLAVYE.md).
 *
 * Elemanlar metin (const char *), tek karakter değil: Türkçe harfler UTF-8'de
 * 2 bayt ("ş" = C5 9F), tek bir char'a sığmaz. Yazılmayan yerler NULL kalır,
 * yani "bu tuş bir karakter yazmıyor".
 *
 * [0x1E] = "a" yazımı (C99 "designated initializer"): dizinin 0x1E'nci
 * elemanı "a" olsun demek. Böylece 128 elemanı sırayla saymak gerekmiyor.
 */
static const char *const tr_normal[128] = {
    [0x29] = "\"",
    [0x02] = "1", [0x03] = "2", [0x04] = "3", [0x05] = "4", [0x06] = "5",
    [0x07] = "6", [0x08] = "7", [0x09] = "8", [0x0A] = "9", [0x0B] = "0",
    [0x0C] = "*", [0x0D] = "-",

    [0x10] = "q", [0x11] = "w", [0x12] = "e", [0x13] = "r", [0x14] = "t",
    [0x15] = "y", [0x16] = "u", [0x17] = "ı", [0x18] = "o", [0x19] = "p",
    [0x1A] = "ğ", [0x1B] = "ü",

    [0x1E] = "a", [0x1F] = "s", [0x20] = "d", [0x21] = "f", [0x22] = "g",
    [0x23] = "h", [0x24] = "j", [0x25] = "k", [0x26] = "l", [0x27] = "ş",
    [0x28] = "i", [0x2B] = ",",

    [0x56] = "<",
    [0x2C] = "z", [0x2D] = "x", [0x2E] = "c", [0x2F] = "v", [0x30] = "b",
    [0x31] = "n", [0x32] = "m", [0x33] = "ö", [0x34] = "ç", [0x35] = ".",

    [0x39] = " ",
};

/* Shift basılıyken. Türkçe büyük harfler: ı → I, i → İ. */
static const char *const tr_shift[128] = {
    [0x29] = "é",
    [0x02] = "!", [0x03] = "'", [0x04] = "^", [0x05] = "+", [0x06] = "%",
    [0x07] = "&", [0x08] = "/", [0x09] = "(", [0x0A] = ")", [0x0B] = "=",
    [0x0C] = "?", [0x0D] = "_",

    [0x10] = "Q", [0x11] = "W", [0x12] = "E", [0x13] = "R", [0x14] = "T",
    [0x15] = "Y", [0x16] = "U", [0x17] = "I", [0x18] = "O", [0x19] = "P",
    [0x1A] = "Ğ", [0x1B] = "Ü",

    [0x1E] = "A", [0x1F] = "S", [0x20] = "D", [0x21] = "F", [0x22] = "G",
    [0x23] = "H", [0x24] = "J", [0x25] = "K", [0x26] = "L", [0x27] = "Ş",
    [0x28] = "İ", [0x2B] = ";",

    [0x56] = ">",
    [0x2C] = "Z", [0x2D] = "X", [0x2E] = "C", [0x2F] = "V", [0x30] = "B",
    [0x31] = "N", [0x32] = "M", [0x33] = "Ö", [0x34] = "Ç", [0x35] = ":",

    [0x39] = " ",
};

/* AltGr basılıyken. Görevde istenen: @ # $ { [ ] } \ | € < */
static const char *const tr_altgr[128] = {
    [0x29] = "<",
    [0x04] = "#", [0x05] = "$",
    [0x08] = "{", [0x09] = "[", [0x0A] = "]", [0x0B] = "}",
    [0x0C] = "\\", [0x0D] = "|",
    [0x10] = "@", [0x12] = "€",
    [0x56] = "|",
};

/* Harf tuşu mu? Caps Lock yalnızca harfleri etkiler (rakamları ve
 * noktalama işaretlerini değil), bu yüzden ayırt etmemiz gerekiyor. */
static bool is_letter_key(uint8_t key)
{
    return (key >= 0x10 && key <= 0x1B)     /* q w e r t y u ı o p ğ ü */
        || (key >= 0x1E && key <= 0x28)     /* a s d f g h j k l ş i   */
        || (key >= 0x2C && key <= 0x34);    /* z x c v b n m ö ç       */
}

/* ---------------- Tuş olayları (Y1) ---------------- */

static bool ext_pending;        /* Bir önceki bayt e0 muydu? */

/* Yazı yazmayan özel tuşlar (Enter, oklar...). e0'lı ve e0'sız kodlar ayrı
 * bakılır, çünkü aynı kod iki farklı tuşa ait olabilir: 48 tek başına sayı
 * bloğundaki 8 tuşu, e0 48 ise yukarı ok. Özel tuş değilse KEY_NONE döner. */
static enum key_code special_key(uint8_t key, bool ext)
{
    if (ext) {
        switch (key) {
        case 0x48: return KEY_UP;
        case 0x50: return KEY_DOWN;
        case 0x4B: return KEY_LEFT;
        case 0x4D: return KEY_RIGHT;
        case 0x47: return KEY_HOME;
        case 0x4F: return KEY_END;
        case 0x53: return KEY_DELETE;
        case 0x1C: return KEY_ENTER;    /* Sayı bloğundaki Enter */
        default:   return KEY_NONE;
        }
    }
    switch (key) {
    case 0x1C: return KEY_ENTER;
    case 0x0E: return KEY_BACKSPACE;
    case 0x0F: return KEY_TAB;
    case 0x01: return KEY_ESC;
    default:   return KEY_NONE;
    }
}

/* Tuşun o anki değiştiricilere göre yazacağı metni seçer (Y2 + Y3).
 * Tuş bir şey yazmıyorsa NULL döner. */
static const char *key_text(uint8_t key, uint8_t mods)
{
    if (mods & KEYMOD_ALTGR)
        return tr_altgr[key];

    bool upper = (mods & KEYMOD_SHIFT) != 0;

    /* Caps Lock yalnızca harfleri etkiler ve Shift'i tersine çevirir:
     * Caps açık + Shift basılı = küçük harf. Türkçe kuralı (i → İ, ı → I)
     * için ayrı kod gerekmiyor: tr_shift tablosunda zaten öyle yazılı. */
    if ((mods & KEYMOD_CAPS) && is_letter_key(key))
        upper = !upper;

    return upper ? tr_shift[key] : tr_normal[key];
}

/* Metni ev->text'e kopyalar. text 5 bayt: en fazla 4 bayt UTF-8 + '\0'. */
static void set_text(struct key_event *ev, const char *s)
{
    uint32_t i = 0;
    while (s[i] != '\0' && i < sizeof ev->text - 1) {
        ev->text[i] = s[i];
        i++;
    }
    ev->text[i] = '\0';
}

/* Kuyruktaki ham baytları çözüp bir sonraki tuş olayını *ev'e yazar.
 * Yalnızca BASMA olaylarını döndürür. Bırakmalar ve değiştirici tuşlar
 * (Shift vb.) yalnızca iç durumu günceller. Olay yoksa false döner, beklemez. */
bool keyboard_read_event(struct key_event *ev)
{
    uint8_t sc;

    while (keyboard_pop_scancode(&sc)) {
        /* 1) e0 öneki: asıl kod bir sonraki baytta, şimdilik hatırla. */
        if (sc == SC_EXTENDED) {
            ext_pending = true;
            continue;
        }
        bool ext = ext_pending;
        ext_pending = false;

        /* 2) Baytı ikiye ayır: hangi tuş, basıldı mı bırakıldı mı. */
        bool release = (sc & SC_RELEASE) != 0;
        uint8_t key = sc & 0x7F;

        /* 3) Shift, Ctrl, Alt, AltGr, Caps Lock: durumu güncelle, olay yok. */
        if (update_modifiers(key, ext, release))
            continue;

        /* 4) Normal tuşun bırakılması bizi ilgilendirmiyor. */
        if (release)
            continue;

        ev->mods = current_mods();
        ev->text[0] = '\0';

        /* 5) Özel tuş mu (Enter, oklar...)? */
        enum key_code code = special_key(key, ext);
        if (code != KEY_NONE) {
            ev->code = code;
            return true;
        }

        /* 6) Yazılabilir karakter mi? (e0'lı tanımadığımız tuşları atla) */
        const char *s = ext ? NULL : key_text(key, ev->mods);
        if (s == NULL)
            continue;           /* F1, Esc dışı tanımsız tuşlar: yok say */

        ev->code = KEY_CHAR;
        set_text(ev, s);
        return true;
    }
    return false;               /* Kuyruk boş: şimdilik olay yok */
}


/* ---------------- Ekranda deneme (Y1-Y3 testi) ----------------
 *
 * Basılan tuşları çözülmüş hâliyle ekrana yazar: harfler metin olarak,
 * Enter yeni satır, Backspace son karakteri siler, diğer özel tuşlar
 * köşeli parantez içinde adıyla. Komut satırı (Y5) gelince main.c'de
 * onunla değiştirilecek. kprintf seri porta da yazdığı için aynı metin
 * seri logda görünür; otomatik klavye testi (#23) bunu arayacak.
 */

/* Özel tuşun ekranda gösterilecek adı. */
static const char *key_name(enum key_code code)
{
    switch (code) {
    case KEY_ESC:    return "ESC";
    case KEY_LEFT:   return "SOL";
    case KEY_RIGHT:  return "SAG";
    case KEY_UP:     return "YUKARI";
    case KEY_DOWN:   return "ASAGI";
    case KEY_HOME:   return "HOME";
    case KEY_END:    return "END";
    case KEY_DELETE: return "DEL";
    default:         return "?";
    }
}

_Noreturn void keyboard_scancode_test(void)
{
    if (!keyboard_init()) {
        kprintf("Klavye denetleyicisi cevap vermedi, klavye testi yapilamiyor.\n");
        arch_halt();
    }

    kprintf("\nKlavye testi (Türkçe Q): QEMU penceresine tıklayıp yazın.\n");
    kprintf("Enter yeni satır, Backspace siler, oklar [YUKARI] gibi görünür.\n\n");

    for (;;) {
        keyboard_poll();        /* E7'den sonra bu satır kalkacak: baytları IRQ1 getirecek */

        struct key_event ev;
        while (keyboard_read_event(&ev)) {
            switch (ev.code) {
            case KEY_CHAR:      kprintf("%s", ev.text); break;  /* "a", "ş", "€" */
            case KEY_ENTER:     kprintf("\n");          break;
            case KEY_BACKSPACE: kprintf("\b \b");       break;  /* geri git, boşluk yaz, geri git */
            case KEY_TAB:       kprintf("\t");          break;
            default:            kprintf("[%s]", key_name(ev.code)); break;
            }
        }

        arch_wait_for_interrupt();  /* Kesmeler açıksa uyu, değilse kısa bekle */
    }
}
