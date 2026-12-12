/*
 * fb.c — Doğrusal framebuffer'a çizim (mimariden bağımsız).
 */
#include <stddef.h>
#include "fb.h"

/* boot_info'daki framebuffer bilgisinin kendi kopyamız. */
static struct framebuffer_info fb;
static bool fb_ready;

bool fb_init(const struct framebuffer_info *info)
{
    /* Şimdilik yalnızca 32 bit piksel ve 8 bitten dar olmayan kanallar
     * destekleniyor (QEMU ve gerçek PC'lerde neredeyse her zaman böyle). */
    if (info->base == 0 || info->bpp != 32 ||
        info->red_size > 8 || info->green_size > 8 || info->blue_size > 8)
        return false;
    fb = *info;
    fb_ready = true;
    return true;
}

/* Renk kanalı 8 bitten darsa (ör. 5 bit) değerin üst bitleri alınır. */
uint32_t fb_rgb(uint8_t r, uint8_t g, uint8_t b)
{
    return ((uint32_t)(r >> (8 - fb.red_size))   << fb.red_shift) |
           ((uint32_t)(g >> (8 - fb.green_size)) << fb.green_shift) |
           ((uint32_t)(b >> (8 - fb.blue_size))  << fb.blue_shift);
}

/* Dikdörtgen doldurur; ekran dışına taşan kısım kırpılır. */
void fb_fill_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t color)
{
    if (!fb_ready || x >= fb.width || y >= fb.height)
        return;
    if (w > fb.width - x)
        w = fb.width - x;
    if (h > fb.height - y)
        h = fb.height - y;

    for (uint32_t row = y; row < y + h; row++) {
        /* Satır adresi = taban + satır * pitch (pitch BAYT cinsinden).
         * volatile: framebuffer cihaz belleğidir, derleyici yazmaları
         * birleştirmesin/atlamasın. */
        volatile uint32_t *line =
            (volatile uint32_t *)(uintptr_t)(fb.base + (uint64_t)row * fb.pitch);
        for (uint32_t col = x; col < x + w; col++)
            line[col] = color;
    }
}

void fb_clear(uint32_t color)
{
    fb_fill_rect(0, 0, fb.width, fb.height, color);
}

void fb_blit_mono(uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                  const uint8_t *bitmap, uint32_t stride, uint32_t fg, uint32_t bg)
{
    if (!fb_ready || x >= fb.width || y >= fb.height)
        return;
    uint32_t vis_w = w < fb.width - x ? w : fb.width - x;
    uint32_t vis_h = h < fb.height - y ? h : fb.height - y;

    for (uint32_t row = 0; row < vis_h; row++) {
        const uint8_t *bits = bitmap + (size_t)row * stride;
        volatile uint32_t *line =
            (volatile uint32_t *)(uintptr_t)(fb.base + (uint64_t)(y + row) * fb.pitch) + x;
        for (uint32_t col = 0; col < vis_w; col++) {
            /* col. piksel: (col/8). baytın, soldan (col%8). biti */
            bool on = bits[col >> 3] & (0x80 >> (col & 7));
            line[col] = on ? fg : bg;
        }
    }
}

void fb_present(uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                const uint32_t *src, uint32_t src_stride)
{
    if (!fb_ready || x >= fb.width || y >= fb.height)
        return;
    uint32_t vis_w = w < fb.width - x ? w : fb.width - x;
    uint32_t vis_h = h < fb.height - y ? h : fb.height - y;

    /* QEMU ve çoğu PC'de framebuffer zaten 0x00RRGGBB (BGRX bayt sırası):
     * o zaman satırları olduğu gibi kopyalarız, çeviri gerekmez. */
    bool same = fb.red_shift == 16 && fb.green_shift == 8 && fb.blue_shift == 0 &&
                fb.red_size == 8 && fb.green_size == 8 && fb.blue_size == 8;

    for (uint32_t row = 0; row < vis_h; row++) {
        const uint32_t *s = src + (size_t)row * src_stride;
        volatile uint32_t *line =
            (volatile uint32_t *)(uintptr_t)(fb.base + (uint64_t)(y + row) * fb.pitch) + x;
        if (same) {
            for (uint32_t col = 0; col < vis_w; col++)
                line[col] = s[col];
        } else {
            for (uint32_t col = 0; col < vis_w; col++)
                line[col] = fb_rgb((uint8_t)(s[col] >> 16), (uint8_t)(s[col] >> 8), (uint8_t)s[col]);
        }
    }
}

uint32_t fb_width(void)
{
    return fb_ready ? fb.width : 0;
}

uint32_t fb_height(void)
{
    return fb_ready ? fb.height : 0;
}
