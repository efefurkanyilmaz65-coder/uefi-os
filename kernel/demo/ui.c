/* ui.c — Tam ekran gösterimlerin ortak çizim yardımcıları (ui.h). */
#include <stdarg.h>
#include "ui.h"
#include "demo.h"
#include "fb.h"
#include "fbcon.h"
#include "font.h"
#include "kprintf.h"
#include "utf8.h"

int ui_w, ui_h;

bool ui_begin(void)
{
    ui_w = fb_width() < DEMO_MAX_W ? (int)fb_width() : DEMO_MAX_W;
    ui_h = fb_height() < DEMO_MAX_H ? (int)fb_height() : DEMO_MAX_H;
    if (ui_w < 1024 || ui_h < 700 || font_width() == 0) {
        kprintf("Bu gösterim en az 1024x700 ekran ister.\n");
        return false;
    }
    fb_clear(fb_rgb(0, 0, 0));
    return true;
}

void ui_present(void)
{
    fb_present((fb_width() - (uint32_t)ui_w) / 2, (fb_height() - (uint32_t)ui_h) / 2,
               (uint32_t)ui_w, (uint32_t)ui_h, demo_frame, DEMO_MAX_W);
}

void ui_end(void)
{
    fb_clear(fb_rgb(0, 0, 0));
    fbcon_redraw();
}

void ui_clear(uint32_t color)
{
    ui_rect(0, 0, ui_w, ui_h, color);
}

void ui_rect(int x, int y, int w, int h, uint32_t color)
{
    int x1 = x + w < ui_w ? x + w : ui_w, y1 = y + h < ui_h ? y + h : ui_h;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    for (int row = y; row < y1; row++) {
        uint32_t *line = &demo_frame[row * DEMO_MAX_W];
        for (int col = x; col < x1; col++)
            line[col] = color;
    }
}

void ui_frame(int x, int y, int w, int h, int thick, uint32_t color)
{
    ui_rect(x, y, w, thick, color);
    ui_rect(x, y + h - thick, w, thick, color);
    ui_rect(x, y, thick, h, color);
    ui_rect(x + w - thick, y, thick, h, color);
}

static void glyph(int x, int y, int scale, uint32_t color, uint32_t cp)
{
    const uint8_t *bits = font_glyph_bitmap(font_glyph_index(cp));
    int w = (int)font_width(), h = (int)font_height(), stride = (int)font_bytes_per_row();
    for (int row = 0; row < h; row++)
        for (int col = 0; col < w; col++)
            if (bits[row * stride + col / 8] & (0x80 >> (col & 7)))
                ui_rect(x + col * scale, y + row * scale, scale, scale, color);
}

int ui_text(int x, int y, int scale, uint32_t color, const char *text)
{
    struct utf8_decoder decoder = { 0 };
    for (; *text; text++) {
        uint32_t cps[2];
        int n = utf8_feed(&decoder, (uint8_t)*text, cps);
        for (int i = 0; i < n; i++) {
            glyph(x, y, scale, color, cps[i]);
            x += (int)font_width() * scale;
        }
    }
    return x;
}

int ui_textf(int x, int y, int scale, uint32_t color, const char *fmt, ...)
{
    char line[256];
    va_list ap;
    va_start(ap, fmt);
    kvsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    return ui_text(x, y, scale, color, line);
}

int ui_text_width(int scale, const char *text)
{
    int cells = 0;
    for (; *text; text++)
        cells += ((uint8_t)*text & 0xC0) != 0x80;   /* UTF-8 devam baytlarını sayma */
    return cells * (int)font_width() * scale;
}

void ui_text_center(int y, int scale, uint32_t color, const char *text)
{
    ui_text((ui_w - ui_text_width(scale, text)) / 2, y, scale, color, text);
}

uint32_t ui_mix(uint32_t a, uint32_t b, int t)
{
    uint32_t out = 0;
    for (int shift = 0; shift <= 16; shift += 8) {
        int ca = (a >> shift) & 0xFF, cb = (b >> shift) & 0xFF;
        out |= (uint32_t)(ca + (cb - ca) * t / 256) << shift;
    }
    return out;
}
