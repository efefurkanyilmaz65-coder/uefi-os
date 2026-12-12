/*
 * fb.h — Doğrusal framebuffer'a çizim (mimariden bağımsız).
 *
 * Framebuffer yalnızca bir bellek bölgesidir; adresini, boyutunu ve piksel
 * formatını boot_info'dan öğreniriz. Hiçbir firmware çağrısı gerekmez.
 */
#ifndef KERNEL_FB_H
#define KERNEL_FB_H

#include <stdbool.h>
#include <stdint.h>
#include "boot_info.h"

/* boot_info'daki bilgiyi kendi kopyamıza alır (boot_info'nun bulunduğu
 * bellek ileride geri kazanılacak). Desteklenmeyen formatta false döner. */
bool fb_init(const struct framebuffer_info *info);

/* 8 bitlik R,G,B'yi framebuffer'ın piksel formatına çevirir. */
uint32_t fb_rgb(uint8_t r, uint8_t g, uint8_t b);

void fb_fill_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t color);
void fb_clear(uint32_t color);

/* 1 bit/piksel bit haritası çizer (font glifleri bu formatta): bit 1 → fg,
 * bit 0 → bg. Her satır stride bayt; satırın ilk pikseli ilk baytın en
 * yüksek bitidir. Ekran dışına taşan kısım kırpılır. */
void fb_blit_mono(uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                  const uint8_t *bitmap, uint32_t stride, uint32_t fg, uint32_t bg);

/* RAM'de hazırlanmış bir görüntüyü ekrana kopyalar (çift tampon). src'deki
 * pikseller 0x00RRGGBB biçimindedir; framebuffer'ın biçimi farklıysa her piksel
 * çevrilir. src_stride: src'de bir satırın PİKSEL sayısı. Taşan kısım kırpılır. */
void fb_present(uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                const uint32_t *src, uint32_t src_stride);

uint32_t fb_width(void);
uint32_t fb_height(void);

#endif /* KERNEL_FB_H */
