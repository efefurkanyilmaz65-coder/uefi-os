/*
 * utf8.c — Bayt bayt beslenen UTF-8 çözücü (bkz. utf8.h).
 */
#include "utf8.h"

/* Bir dizinin ilk baytını işler: ASCII ise hemen çıkar, değilse durumu kurar. */
static int start_sequence(struct utf8_decoder *d, uint8_t b, uint32_t *out)
{
    if (b < 0x80) {                 /* 0xxxxxxx: ASCII, tek bayt */
        *out = b;
        return 1;
    }
    if ((b & 0xE0) == 0xC0) {       /* 110xxxxx: 1 devam baytı gelecek */
        d->cp = b & 0x1F;
        d->need = 1;
        d->min = 0x80;
    } else if ((b & 0xF0) == 0xE0) { /* 1110xxxx: 2 devam baytı */
        d->cp = b & 0x0F;
        d->need = 2;
        d->min = 0x800;
    } else if ((b & 0xF8) == 0xF0) { /* 11110xxx: 3 devam baytı */
        d->cp = b & 0x07;
        d->need = 3;
        d->min = 0x10000;
    } else {                        /* 10xxxxxx tek başına ya da 0xF8+: geçersiz */
        *out = UTF8_REPLACEMENT;
        return 1;
    }
    return 0;
}

int utf8_feed(struct utf8_decoder *d, uint8_t b, uint32_t out[2])
{
    if (d->need == 0)
        return start_sequence(d, b, &out[0]);

    if ((b & 0xC0) != 0x80) {
        /* Devam baytı bekliyorduk ama yeni bir dizi başladı: yarım kalan
         * karakter yerine U+FFFD, ardından bu baytı baştan işle. */
        d->need = 0;
        out[0] = UTF8_REPLACEMENT;
        return 1 + start_sequence(d, b, &out[1]);
    }

    d->cp = (d->cp << 6) | (b & 0x3F);  /* Her devam baytı 6 bit taşır */
    if (--d->need > 0)
        return 0;

    /* Dizi tamamlandı. Geçersiz durumlar:
     *  - overlong: değer daha kısa bir diziyle yazılabilirdi (ör. C0 80 = 0)
     *  - UTF-16 vekil (surrogate) aralığı D800-DFFF: tek başına karakter değil
     *  - Unicode'un üst sınırı 10FFFF'i aşmak */
    uint32_t cp = d->cp;
    if (cp < d->min || (cp >= 0xD800 && cp <= 0xDFFF) || cp > 0x10FFFF)
        cp = UTF8_REPLACEMENT;
    out[0] = cp;
    return 1;
}
