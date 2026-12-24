/* Çalışan çekirdeğin .text baytlarını onaltılık sütunlarda gösterir. */
#include "arch.h"
#include "demo.h"
#include "fb.h"
#include "fbcon.h"
#include "font.h"
#include "keyboard.h"
#include "kprintf.h"
#include "ksym.h"
#include "shell.h"
#include "string.h"

extern const uint8_t __kernel_start[], __kernel_text_end[];
static const char hex[] = "0123456789ABCDEF";

struct rain_view {
    unsigned w, h, fw, fh, stride, columns, rows;
    const uint8_t *glyphs[16];
};

static void frame_glyph(const struct rain_view *v, unsigned x, unsigned y,
                        const uint8_t *glyph, uint32_t color)
{
    for (unsigned row = 0; row < v->fh; row++)
        for (unsigned col = 0; col < v->fw; col++)
            if (glyph[row * v->stride + col / 8] & (0x80u >> (col % 8)))
                demo_frame[(y + row) * DEMO_MAX_W + x + col] = color;
}

static void frame_text(const struct rain_view *v, unsigned y, const char *s, uint32_t color)
{
    for (unsigned x = v->fw; *s && x + v->fw <= v->w; s++, x += v->fw)
        frame_glyph(v, x, y, font_glyph_bitmap(font_glyph_index((uint8_t)*s)), color);
}

static size_t head_offset(uint64_t tick, unsigned col, size_t size)
{
    return (113u * col + tick / (1u + col % 3u)) % size;
}

static void paint_rain(const struct rain_view *v, size_t size, uint64_t tick,
                       unsigned selected, const char *sample)
{
    const unsigned trail = 12;
    memset(demo_frame, 0, v->h * DEMO_MAX_W * sizeof demo_frame[0]);
    frame_text(v, 0, "KERNEL .text   |   Space: durdur   Oklar: sec   Esc: cik", 0xB3F9CC);
    for (unsigned col = 0; col < v->columns; col++) {
        unsigned head = (tick / (1u + col % 3u) + col * 7u) % (v->rows + trail);
        size_t offset = head_offset(tick, col, size);
        unsigned x = 3 * col * v->fw;
        for (unsigned dist = 0; dist < trail; dist++) {
            if (head < dist || head - dist >= v->rows)
                continue;
            size_t index = (offset + size - dist % size) % size;
            uint8_t byte = __kernel_start[index];
            unsigned y = (head - dist + 2) * v->fh;
            uint32_t color = !dist ? 0xBCFFD5 : (uint32_t)(185u - 12u * dist) << 8;
            if (sample && col == selected)
                color = !dist ? 0xFFF2AE : 0xA5AA43;
            frame_glyph(v, x, y, v->glyphs[byte >> 4], color);
            frame_glyph(v, x + v->fw, y, v->glyphs[byte & 15], color);
        }
    }
    if (sample)
        frame_text(v, (v->rows + 2) * v->fh, sample, 0xFFF2AE);
    fb_present((fb_width() - v->w) / 2, (fb_height() - v->h) / 2,
               v->w, v->h, demo_frame, DEMO_MAX_W);
}

static void describe_sample(char *line, size_t capacity, size_t size, uint64_t tick, unsigned col)
{
    size_t index = head_offset(tick, col, size);
    size_t count = size - index < 8 ? size - index : 8;
    char bytes[17];
    for (size_t i = 0; i < count; i++) {
        uint8_t byte = __kernel_start[index + i];
        bytes[2 * i] = hex[byte >> 4];
        bytes[2 * i + 1] = hex[byte & 15];
    }
    bytes[count * 2] = '\0';

    unsigned long long addr = (uintptr_t)__kernel_start + index;
    uint64_t offset;
    const char *name = ksym_lookup(addr, &offset);
    ksnprintf(line, capacity, "%u. sutun  0x%llx  %s+0x%llx  %s", col + 1, addr,
              name ? name : "?", (unsigned long long)(name ? offset : 0), bytes);

    /* Konsol hücrelerini değiştirmeden objdump karşılaştırmasını besle. */
    char log[128];
    ksnprintf(log, sizeof log, "Yağmur örneği: %llx %s %s\r\n", addr, bytes, name ? name : "?");
    for (const char *p = log; *p; p++)
        arch_serial_putc(*p);
}

static void command_yagmur(const struct command_args *args)
{
    if (args->argc != 1) {
        kprintf("Kullanım: yağmur\n");
        return;
    }
    uintptr_t start = (uintptr_t)__kernel_start, end = (uintptr_t)__kernel_text_end;
    struct rain_view v = {
        .w = fb_width() < DEMO_MAX_W ? fb_width() : DEMO_MAX_W,
        .h = fb_height() < DEMO_MAX_H ? fb_height() : DEMO_MAX_H,
        .fw = font_width(), .fh = font_height(), .stride = font_bytes_per_row(),
    };
    if (!v.fw || !v.fh || v.w < 56 * v.fw || v.h < 10 * v.fh || end <= start) {
        kprintf("Yağmur için ekran, font veya çekirdek kodu hazır değil.\n");
        return;
    }
    v.columns = v.w / (3 * v.fw);
    v.rows = v.h / v.fh - 4;
    for (unsigned i = 0; i < 16; i++)
        v.glyphs[i] = font_glyph_bitmap(font_glyph_index((uint8_t)hex[i]));

    kprintf("Yağmur açıldı. Boşluk ile durdur, Esc ile çık.\n");
    fb_clear(fb_rgb(0, 0, 0));
    uint64_t interval = arch_cycles_per_second() / 30;
    uint64_t tick = 0, last_frame = arch_cycles();
    bool paused = false, dirty = true;
    unsigned selected = 0;
    char sample[128];
    for (;;) {
        keyboard_poll();
        struct key_event event;
        while (keyboard_read_event(&event)) {
            if (event.code == KEY_ESC)
                goto done;
            if (event.code == KEY_CHAR && event.text[0] == ' ') {
                paused = !paused;
            } else if (paused && event.code == KEY_RIGHT) {
                selected = (selected + 1) % v.columns;
            } else if (paused && event.code == KEY_LEFT) {
                selected = (selected + v.columns - 1) % v.columns;
            } else {
                continue;
            }
            if (paused)
                describe_sample(sample, sizeof sample, end - start, tick, selected);
            dirty = true;
        }
        uint64_t cycles = arch_cycles();
        if (!paused && cycles - last_frame >= interval) {
            tick++;
            last_frame = cycles;
            dirty = true;
        }
        if (dirty) {
            paint_rain(&v, end - start, tick, selected, paused ? sample : NULL);
            dirty = false;
        }
        arch_wait_for_interrupt();
    }

done:
    fbcon_redraw();
    kprintf("Yağmur kapatıldı.\n");
}

SHELL_COMMAND(yagmur, "yağmur", command_yagmur, "Çekirdeğin kod baytlarını animasyonla gösterir.");
