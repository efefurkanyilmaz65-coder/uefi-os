/*
 * font.h — PSF (PC Screen Font) bitmap fontları.
 *
 * PSF, Linux konsolunun font formatıdır. Her glif sabit boyutlu bir bit
 * haritasıdır: her satır (genişlik+7)/8 bayt, 1 biti = ön plan pikseli,
 * en soldaki piksel en yüksek bittir. İki sürümü var:
 *   PSF1: genişlik her zaman 8, 256 ya da 512 glif, Unicode tablosu UTF-16
 *   PSF2: her boyut, Unicode tablosu UTF-8
 * Unicode tablosu "glif N hangi karakter(ler)i gösterir" bilgisini verir;
 * böylece ş, ğ, İ gibi harfler doğru glife eşlenir.
 */
#ifndef KERNEL_FONT_H
#define KERNEL_FONT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Kernel'e gömülü font dosyası (kernel/video/font_data.c, .incbin) */
extern const uint8_t font_psf_start[], font_psf_end[];

/* Font dosyasını ayrıştırır, Unicode eşlemesini kurar. */
bool font_load(const void *data, size_t size);

uint32_t font_width(void);
uint32_t font_height(void);
uint32_t font_bytes_per_row(void);  /* Bir glif satırının bayt sayısı */

/* Kod noktasının glif numarası. Fontta yoksa yedek glif (U+FFFD ya da '?'). */
uint32_t font_glyph_index(uint32_t codepoint);

/* Glif numarasından bit haritası (height * bytes_per_row bayt) */
const uint8_t *font_glyph_bitmap(uint32_t index);

/* Kod noktası fontta gerçekten var mı (yedeğe düşmeden)? */
bool font_has(uint32_t codepoint);

#endif /* KERNEL_FONT_H */
