/* saat.c — CMOS verisini canlı analog saat olarak gösterir. */
#include "arch.h"
#include "demo.h"
#include "demo_text.h"
#include "fbcon.h"
#include "keyboard.h"
#include "kprintf.h"
#include "rtc.h"
#include "string.h"
#include "shell.h"
#include "sin_table.h"

#define BACKGROUND 0x101A29u
#define FACE       0x182639u
#define TICK       0x71849Du
#define LIGHT      0xE7EEF8u
#define ACCENT     0x63D7C8u

static const char *const months[] = {
    "Ocak", "Şubat", "Mart", "Nisan", "Mayıs", "Haziran", "Temmuz", "Ağustos",
    "Eylül", "Ekim", "Kasım", "Aralık",
};
static const char *const weekdays[] = {
    "Pazar", "Pazartesi", "Salı", "Çarşamba", "Perşembe", "Cuma", "Cumartesi",
};

static const char *weekday(const struct arch_datetime *now)
{
    static const unsigned offsets[] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    unsigned year = now->year - (now->month < 3);
    unsigned day = (year + year / 4 - year / 100 + year / 400 +
                    offsets[now->month - 1] + now->day) % 7;
    return weekdays[day];
}

static void dial_mark(int center, int angle, int inner, int outer, uint32_t color)
{
    int dx = sin_table[angle];
    int dy = -sin_table[(angle + SIN_STEPS / 4) % SIN_STEPS];
    for (int r = inner; r <= outer; r++) {
        int x = center + r * dx / SIN_ONE;
        int y = center + r * dy / SIN_ONE;
        demo_frame[y * DEMO_MAX_W + x] = color;
        demo_frame[y * DEMO_MAX_W + x + 1] = color;
    }
}

static void paint_dial(unsigned y, int size, const struct arch_datetime *now,
                      unsigned fraction)
{
    int center = size / 2, radius = center - 3;
    for (int row = 0; row < size; row++) {
        for (int col = 0; col < size; col++) {
            int dx = col - center, dy = row - center;
            int distance = dx * dx + dy * dy;
            uint32_t color = BACKGROUND;
            if (distance <= radius * radius)
                color = distance >= (radius - 2) * (radius - 2) ? TICK : FACE;
            demo_frame[row * DEMO_MAX_W + col] = color;
        }
    }

    for (int i = 0; i < 60; i++) {
        bool major = i % 5 == 0;
        dial_mark(center, i * SIN_STEPS / 60, radius - (major ? 13 : 7),
                  radius - 4, major ? LIGHT : TICK);
    }

    unsigned minutes = now->hour % 12 * 60u + now->minute;
    int hour = minutes * SIN_STEPS / 720;
    int minute = (now->minute * 60u + now->second) * SIN_STEPS / 3600;
    int second = (now->second * 1000u + fraction) * SIN_STEPS / 60000;
    dial_mark(center, hour, -3, radius * 52 / 100, LIGHT);
    dial_mark(center, minute, -4, radius * 72 / 100, LIGHT);
    dial_mark(center, second, -radius / 8, radius * 82 / 100, ACCENT);
    fb_present((fb_width() - (unsigned)size) / 2, y, size, size, demo_frame, DEMO_MAX_W);
}

static void paint_reading(unsigned y, const struct arch_datetime *now,
                          const struct arch_rtc_sample *raw, uint32_t foreground,
                          uint32_t background)
{
    char date[64], fields[72], time[24], log[80];
    ksnprintf(date, sizeof date, "%u %s %u %s", (unsigned)now->day,
              months[now->month - 1], (unsigned)now->year, weekday(now));
    ksnprintf(time, sizeof time, "%02u:%02u:%02u",
              (unsigned)now->hour, (unsigned)now->minute, (unsigned)now->second);
    ksnprintf(fields, sizeof fields, "CMOS ham (hex)  %02X %02X %02X  %02X %02X %02X  B:%02X",
              (unsigned)raw->year, (unsigned)raw->month, (unsigned)raw->day,
              (unsigned)raw->hour, (unsigned)raw->minute, (unsigned)raw->second,
              (unsigned)raw->mode);

    unsigned line = font_height() + 5;
    fb_fill_rect(0, y, fb_width(), 3 * line, background);
    demo_text(20, y, time, foreground, background);
    demo_text(20, y + line, date, foreground, background);
    demo_text(20, y + 2 * line, fields, foreground, background);

    ksnprintf(log, sizeof log, "Saat: %04u-%02u-%02u %s %s", (unsigned)now->year,
              (unsigned)now->month, (unsigned)now->day, time, weekday(now));
    demo_serial_line(log);
}

static void command_saat(const struct command_args *args)
{
    if (args->argc != 1) {
        kprintf("Kullanım: saat\n");
        return;
    }
    unsigned width = fb_width(), height = fb_height(), line = font_height() + 5;
    if (width < 50 * font_width() || height < 5 * line + 120 || !font_height() || !font_width()) {
        kprintf("Saat için ekran veya konsol fontu hazır değil.\n");
        return;
    }

    struct arch_datetime now;
    struct arch_rtc_sample raw;
    if (!arch_rtc_read_with_raw(&now, &raw)) {
        kprintf("Tarih ve saat okunamadı.\n");
        return;
    }

    unsigned dial_y = line + 20;
    unsigned available = height - dial_y - 3 * line - 12;
    unsigned size = available < width ? available : width;
    if (size > 480)
        size = 480;
    size &= ~1u;
    unsigned reading_y = dial_y + size + 6;

    uint32_t bg = fb_rgb(0x10, 0x1A, 0x29), fg = fb_rgb(0xE7, 0xEE, 0xF8);
    kprintf("Saat açıldı. Esc ile çıkılır.\n");
    fb_clear(bg);
    demo_text(20, 12, "CMOS gerçek zaman saati | Esc: çıkış", fg, bg);
    paint_reading(reading_y, &now, &raw, fg, bg);

    uint64_t hz = arch_cycles_per_second();
    uint64_t second_start = arch_cycles();
    uint64_t last_poll = second_start, last_frame = second_start;
    paint_dial(dial_y, (int)size, &now, 0);
    for (;;) {
        keyboard_poll();
        struct key_event event;
        while (keyboard_read_event(&event)) {
            if (event.code == KEY_ESC)
                goto done;
        }

        uint64_t cycles = arch_cycles();
        if (cycles - last_poll >= hz / 25) {
            last_poll = cycles;
            struct arch_datetime next;
            struct arch_rtc_sample next_raw;
            if (arch_rtc_read_with_raw(&next, &next_raw) &&
                memcmp(&next_raw, &raw, sizeof raw) != 0) {
                now = next;
                raw = next_raw;
                second_start = cycles;
                paint_reading(reading_y, &now, &raw, fg, bg);
            }
        }
        if (cycles - last_frame >= hz / 30) {
            last_frame = cycles;
            uint64_t elapsed = cycles - second_start;
            unsigned fraction = elapsed < hz ? (unsigned)(elapsed * 1000 / hz) : 999;
            paint_dial(dial_y, (int)size, &now, fraction);
        }
        arch_wait_for_interrupt();
    }

done:
    fbcon_redraw();
    kprintf("Saat kapatıldı.\n");
}

SHELL_COMMAND(saat, "saat", command_saat, "Canlı analog CMOS saatini açar (Esc ile döner).");
