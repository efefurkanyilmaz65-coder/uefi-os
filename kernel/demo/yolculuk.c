/* yolculuk.c — Türkçe Q girdisini ham koddan glif piksellerine izler. */
#include "demo_text.h"
#include "fbcon.h"
#include "keyboard.h"
#include "kprintf.h"
#include "shell.h"

#define STAGES 5u

struct key_trace {
    uint32_t codepoint;
    const uint8_t *bitmap;
    char steps[STAGES][128];
};

static bool trace_key(const struct key_event *event, struct key_trace *trace)
{
    struct utf8_decoder decoder = { 0 };
    char bytes[13] = "";
    unsigned length = 0;
    uint32_t cps[2];
    for (unsigned i = 0; event->text[i]; i++) {
        uint8_t byte = (uint8_t)event->text[i];
        int count = utf8_feed(&decoder, byte, cps);
        if (count == 1)
            trace->codepoint = cps[0];
        length += (unsigned)ksnprintf(bytes + length, sizeof bytes - length,
                                     "%s%02X", i ? " " : "", (unsigned)byte);
    }
    if (decoder.need || !event->text[0])
        return false;

    uint32_t glyph = font_glyph_index(trace->codepoint);
    trace->bitmap = font_glyph_bitmap(glyph);
    unsigned bitmap_bytes = font_height() * font_bytes_per_row();
    ksnprintf(trace->steps[0], sizeof trace->steps[0], "1. PS/2 kodu: %02X",
              (unsigned)event->scancode);
    ksnprintf(trace->steps[1], sizeof trace->steps[1], "2. Türkçe Q: %s%s%s%s",
              event->text, event->mods & KEYMOD_SHIFT ? "  Shift" : "",
              event->mods & KEYMOD_ALTGR ? "  AltGr" : "",
              event->mods & KEYMOD_CAPS ? "  Caps Lock" : "");
    ksnprintf(trace->steps[2], sizeof trace->steps[2], "3. U+%04X  UTF-8: %s",
              (unsigned)trace->codepoint, bytes);
    ksnprintf(trace->steps[3], sizeof trace->steps[3], "4. PSF glifi %u, %u bayt%s",
              (unsigned)glyph, bitmap_bytes,
              font_has(trace->codepoint) ? "" : " (yedek glif)");
    ksnprintf(trace->steps[4], sizeof trace->steps[4], "5. Glifin büyütülmüş pikselleri");

    char log[96];
    ksnprintf(log, sizeof log, "Yolculuk: %02X → %s → U+%04X → %s",
              (unsigned)event->scancode, event->text, (unsigned)trace->codepoint, bytes);
    demo_serial_line(log);
    return true;
}

static void paint_bitmap(const uint8_t *bitmap, unsigned y, uint32_t fg, uint32_t bg)
{
    unsigned rows = font_height(), stride = font_bytes_per_row();
    unsigned columns = font_width();
    unsigned size = (fb_height() - y - 12) / rows;
    unsigned max_width = (fb_width() / 2 - 20) / columns;
    if (size > max_width)
        size = max_width;
    if (size > 16)
        size = 16;

    for (unsigned row = 0; row < rows; row++) {
        for (unsigned col = 0; col < columns; col++) {
            bool ink = (bitmap[row * stride + col / 8] & (0x80u >> (col % 8))) != 0;
            fb_fill_rect(fb_width() / 2 + col * size, y + row * size, size - 1, size - 1,
                         ink ? fg : bg);
        }
    }
}

static void paint_stage(const struct key_trace *trace, unsigned stage, unsigned line,
                        uint32_t fg, uint32_t bg)
{
    demo_text(20, (stage + 1) * line, trace->steps[stage - 1], fg, bg);

    if (stage == 4) {
        unsigned y = 7 * line;
        unsigned limit = (fb_height() - y - 10) / font_height();
        unsigned stride = font_bytes_per_row();
        for (unsigned row = 0; row < font_height() && row < limit; row++) {
            unsigned first_byte = row * stride;
            char bytes[32] = "";
            unsigned length = 0;
            for (unsigned col = 0; col < stride && col < 10; col++) {
                length += (unsigned)ksnprintf(bytes + length, sizeof bytes - length,
                                              "%02X ", (unsigned)trace->bitmap[first_byte + col]);
            }
            demo_text(20, y + row * font_height(), bytes, fg, bg);
        }
    }
    if (stage == 5)
        paint_bitmap(trace->bitmap, 7 * line, fg, fb_rgb(30, 50, 66));
}

static void command_yolculuk(const struct command_args *args)
{
    if (args->argc != 1) {
        kprintf("Kullanım: yolculuk\n");
        return;
    }
    unsigned line = font_height() + 6;
    if (!font_width() || !font_height() || fb_width() < 50 * font_width() ||
        fb_height() < 7 * line + 12 + 2 * font_height()) {
        kprintf("Yolculuk için ekran veya konsol fontu hazır değil.\n");
        return;
    }

    uint32_t bg = fb_rgb(12, 23, 34), fg = fb_rgb(151, 237, 218);
    kprintf("Yolculuk açıldı. Esc ile çıkılır.\n");
    fb_clear(bg);
    demo_text(20, 12, "Bir tuşa basın | Esc: çıkış", fg, bg);

    struct key_trace trace = { 0 };
    uint64_t interval = arch_cycles_per_second() / 3, next_stage = 0;
    unsigned stage = STAGES;
    for (;;) {
        keyboard_poll();
        struct key_event event;
        while (keyboard_read_event(&event)) {
            if (event.code == KEY_ESC)
                goto done;
            if (event.code == KEY_CHAR && trace_key(&event, &trace)) {
                fb_fill_rect(0, line * 2, fb_width(), fb_height() - line * 2, bg);
                stage = 0;
                next_stage = arch_cycles();
            }
        }

        uint64_t now = arch_cycles();
        if (stage < STAGES && now >= next_stage) {
            paint_stage(&trace, ++stage, line, fg, bg);
            next_stage = now + interval;
        }
        arch_wait_for_interrupt();
    }

done:
    fbcon_redraw();
    kprintf("Yolculuk kapatıldı.\n");
}

SHELL_COMMAND(yolculuk, "yolculuk", command_yolculuk,
              "Tuş kodunu, Türkçe Q karşılığını ve glif piksellerini gösterir.");
