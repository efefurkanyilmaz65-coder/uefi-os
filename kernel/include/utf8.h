/*
 * utf8.h — Bayt bayt beslenen UTF-8 çözücü.
 *
 * UTF-8'de bir karakter (kod noktası) 1-4 bayttır:
 *   0xxxxxxx                              U+0000  - U+007F  (ASCII)
 *   110xxxxx 10xxxxxx                     U+0080  - U+07FF  (ör. ş = C5 9F)
 *   1110xxxx 10xxxxxx 10xxxxxx            U+0800  - U+FFFF  (ör. € = E2 82 AC)
 *   11110xxx 10xxxxxx 10xxxxxx 10xxxxxx   U+10000 - U+10FFFF
 * Konsol baytları tek tek aldığı için çözücü yarım kalan karakteri hatırlar.
 */
#ifndef KERNEL_UTF8_H
#define KERNEL_UTF8_H

#include <stdint.h>

#define UTF8_REPLACEMENT 0xFFFD  /* Geçersiz dizi yerine konan "�" karakteri */

struct utf8_decoder {
    uint32_t cp;        /* Şimdiye kadar biriken bitler */
    uint32_t min;       /* Bu uzunluk için en küçük geçerli değer (overlong kontrolü) */
    int need;           /* Beklenen devam baytı sayısı */
};

/* Bir bayt verir. Tamamlanan kod noktalarını out[]'a yazar ve sayısını
 * döner (0, 1 veya 2). 2 olabilir: yarım kalmış bir dizinin ardından yeni
 * bir karakter başlarsa önce U+FFFD, sonra yeni karakter (ASCII ise) çıkar. */
int utf8_feed(struct utf8_decoder *d, uint8_t byte, uint32_t out[2]);

#endif /* KERNEL_UTF8_H */
