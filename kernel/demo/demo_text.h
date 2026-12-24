#ifndef KERNEL_DEMO_TEXT_H
#define KERNEL_DEMO_TEXT_H

#include "arch.h"
#include "fb.h"
#include "font.h"
#include "utf8.h"

static inline void demo_text(unsigned x, unsigned y, const char *text,
                             uint32_t fg, uint32_t bg)
{
    struct utf8_decoder decoder = { 0 };
    uint32_t width = font_width(), height = font_height();
    for (; *text; text++) {
        uint32_t cps[2];
        int count = utf8_feed(&decoder, (uint8_t)*text, cps);
        for (int i = 0; i < count; i++) {
            const uint8_t *glyph = font_glyph_bitmap(font_glyph_index(cps[i]));
            fb_blit_mono(x, y, width, height, glyph, font_bytes_per_row(), fg, bg);
            x += width;
        }
    }
}

/* Demo sırasında konsolun hücreleri değişmeden seri teste bilgi ver. */
static inline void demo_serial_line(const char *text)
{
    for (; *text; text++)
        arch_serial_putc(*text);
    arch_serial_putc('\r');
    arch_serial_putc('\n');
}

#endif
