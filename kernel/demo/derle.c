/*
 * derle.c — "derle" komutu: yazılan formül her tuşta makine koduna çevrilir ve ekranın
 * her pikseli o kod çalıştırılarak boyanır. Bütün çekirdekler birlikte çizer.
 */
#include "arch.h"
#include "demo.h"
#include "demo_text.h"
#include "formula.h"
#include "keyboard.h"
#include "kprintf.h"
#include "shell.h"
#include "smp.h"
#include "step.h"
#include "string.h"
#include "timer.h"
#include "ui.h"

#define TOP    116                  /* Desenin başladığı satır */
#define VIEW_W 840
#define VIEW_H 640
#define BAND   16                   /* Çekirdeklere dağıtılan şerit yüksekliği */
#define DOT    2                    /* Bir nokta 2x2 piksel */

static const char *const examples[] = {
    "x^y+t",
    "sin(x+t)+sin(y*2-t)+sin(x+y)",
    "(x*x+y*y)/40-t*2",
    "(x&y)+t*2",
    "sin(x*x/90+t)^sin(y*y/90-t)",
    "x*y/20+t",
    "60000/(y*y/8+9)*x/300^60000/(y*y/8+9)+t*2",
    "(x^y)%(t%97+3)*40",
};
#define EXAMPLES (int)(sizeof examples / sizeof examples[0])

/* Çalışan kod hiç bozulmasın diye yenisi öbür tampona derlenir. */
static struct jit_code buffers[2];
static const struct jit_code *active;
static jit_function run;
static int now_t, next_band;
static uint32_t colors[256];

/* Her çekirdekte çalışır: sıradaki şeridi alır, her nokta için üretilen kodu çağırır. */
static void draw_bands(int core)
{
    (void)core;
    int band;
    jit_sync();
    while ((band = __atomic_fetch_add(&next_band, 1, __ATOMIC_RELAXED)) < VIEW_H / BAND) {
        for (int y = band * BAND; y < (band + 1) * BAND; y += DOT) {
            uint32_t *a = &demo_frame[(TOP + y) * DEMO_MAX_W], *b = a + DEMO_MAX_W;
            for (int x = 0; x < VIEW_W; x += DOT) {
                int v = run((x - VIEW_W / 2) / DOT, (y - VIEW_H / 2) / DOT, now_t);
                a[x] = a[x + 1] = b[x] = b[x + 1] = colors[v & 255];
            }
        }
    }
}

/* Üretilen makine kodunun listesi: baytlar bellekten okunur. */
static void draw_code(int changed_ms)
{
    int x = VIEW_W + 16, rows = (VIEW_H - 30) / 18;
    ui_rect(VIEW_W, TOP, ui_w - VIEW_W, VIEW_H, 0x0A0E16);
    ui_textf(x, TOP + 4, 1, 0xFFE640, "ÜRETİLEN MAKİNE KODU: %d komut, %d bayt", active->count,
             active->size);
    int flash = changed_ms < 500 ? 256 - changed_ms / 2 : 0;    /* Yeni kod parlasın */
    for (int i = 0; i < active->count && i < rows; i++) {
        int y = TOP + 28 + i * 18, start = active->starts[i];
        int end = i + 1 < active->count ? active->starts[i + 1] : active->size;
        if (i == rows - 1 && active->count > rows) {
            ui_textf(x, y, 1, 0x7088B0, "... %d komut daha", active->count - i);
            break;
        }
        const char *name, *meaning;
        step_describe((uintptr_t)&active->bytes[start], &name, &meaning);
        uint32_t color = ui_mix(0x70D0A0, 0xFFFFFF, flash);
        for (int b = start; b < end; b++)
            ui_textf(x + (b - start) * 24, y, 1, color, "%02x", active->bytes[b]);
        ui_text(x + 136, y, 1, ui_mix(0xFFFFFF, 0xFFE640, flash), name);
        ui_text(x + 200, y, 1, 0x90A4C0, meaning);
    }
}

static void command_derle(const struct command_args *args)
{
    char text[96] = "";
    for (int i = 1; i < args->argc; i++)
        strlcpy(text + strlen(text), args->argv[i], sizeof text - strlen(text));
    int example = 0;
    if (args->argc == 1)
        strlcpy(text, examples[0], sizeof text);

    int error_at;
    run = formula_compile(text, &buffers[0], &error_at);
    if (!run) {
        kprintf("Formül anlaşılmadı (%d. karakter). Örnek: derle x^y+t\n", error_at + 1);
        return;
    }
    active = &buffers[0];
    if (!ui_begin())
        return;
    kprintf("Derle açıldı.\n");

    static const uint32_t stops[5] = { 0x100828, 0x7A2BE0, 0xFF5A7A, 0xFFE27A, 0x100828 };
    for (int i = 0; i < 256; i++)
        colors[i] = ui_mix(stops[i / 64], stops[i / 64 + 1], i % 64 * 4);

    /* Uyuyan çekirdekleri de işe kat (cekirdekler.c). */
    int found = smp_detect(args->bi), cores = 1;
    uint64_t hz = arch_cycles_per_second(), ignored;
    while (cores < found && timer_hz() && smp_wake(cores, &ignored))
        cores++;

    uint64_t start = arch_cycles(), changed_at = start, compile_ns = 0;
    bool dirty = true, valid = true;
    for (bool running = true; running;) {
        keyboard_poll();
        struct key_event ev;
        while (keyboard_read_event(&ev)) {
            size_t n = strlen(text);
            if (ev.code == KEY_ESC) {
                running = false;
            } else if (ev.code == KEY_TAB) {
                example = (example + 1) % EXAMPLES;
                strlcpy(text, examples[example], sizeof text);
                dirty = true;
            } else if (ev.code == KEY_BACKSPACE && n > 0) {
                text[n - 1] = '\0';
                dirty = true;
            } else if (ev.code == KEY_CHAR && n + 1 < 50 && (uint8_t)ev.text[0] < 0x80) {
                /* Türkçe Q'da ı ve i ayrı tuşlar; "sin" ikisiyle de yazılabilsin. */
                strlcpy(text + n, ev.text, sizeof text - n);
                dirty = true;
            } else if (ev.code == KEY_CHAR && strcmp(ev.text, "ı") == 0 && n + 1 < 50) {
                strlcpy(text + n, "i", sizeof text - n);
                dirty = true;
            }
        }
        if (dirty) {
            struct jit_code *spare = active == &buffers[0] ? &buffers[1] : &buffers[0];
            uint64_t before = arch_cycles();
            jit_function fresh = formula_compile(text, spare, &error_at);
            uint64_t cycles = arch_cycles() - before;
            valid = fresh != NULL;
            if (valid) {
                run = fresh;
                active = spare;
                compile_ns = cycles * 1000 / (hz / 1000000);
                changed_at = arch_cycles();
                char line[128];
                ksnprintf(line, sizeof line, "Derle: %s -> f(10,6,2) = %d", text, run(10, 6, 2));
                demo_serial_line(line);
            }
            dirty = false;
        }

        now_t = (int)((arch_cycles() - start) / (hz / 60));
        next_band = 0;
        uint64_t before = arch_cycles();
        smp_run(draw_bands, cores);
        uint64_t us = (arch_cycles() - before) / (hz / 1000000) + 1;
        uint64_t rate = (uint64_t)(VIEW_W / DOT) * (VIEW_H / DOT) * 10 / us;    /* 0,1 milyon/sn */

        ui_rect(0, 0, ui_w, TOP, 0x0A0E16);
        ui_rect(0, TOP + VIEW_H, ui_w, ui_h - TOP - VIEW_H, 0x0A0E16);
        ui_text(20, 10, 1, 0x90A4C0,
                "Bir formül yaz. Çekirdek onu makine koduna çevirir, işlemci her piksel için çalıştırır.");
        int end = ui_text(ui_text(20, 38, 3, 0x7088B0, "= "), 38, 3, valid ? 0xFFFFFF : 0xFF8080, text);
        if (timer_uptime_ms() % 1000 < 500)
            ui_rect(end + 2, 40, 4, 44, 0xFFE640);
        if (!valid)
            ui_text(20 + 48 + error_at * 24, 92, 1, 0xFF8080, "^ henüz tamam değil; son geçerli kod çalışıyor");
        draw_code((int)((arch_cycles() - changed_at) / (hz / 1000)));
        ui_textf(20, ui_h - 38, 1, 0xFFFFFF,
                 "Derleme: %llu,%llu µs    Çizim: saniyede %llu,%llu milyon nokta, %d çekirdek",
                 (unsigned long long)(compile_ns / 1000), (unsigned long long)(compile_ns % 1000 / 100),
                 (unsigned long long)(rate / 10), (unsigned long long)(rate % 10), cores);
        ui_text(20, ui_h - 20, 1, 0x7088B0,
                "Tab: örnek formüller   x y: konum   t: zaman   + - * / % & | ^ ( ) sin()   Esc: çık");
        ui_present();
        arch_wait_for_interrupt();
    }
    smp_sleep();
    ui_end();
    kprintf("Derle kapatıldı.\n");
}

SHELL_COMMAND(derle, "derle", command_derle, "derle [formül]: formülü makine koduna çevirip ekranı onunla boyar.");
