/*
 * olumsuz.c — "ölümsüz" komutu: işlemciye bilerek ölümcül hatalar yaptır, her
 * seferinde kaldığı yerden devam et (recover.h).
 *
 * Kalp monitöründeki atışlar gerçek zamanlayıcı kesmelerini sayar: 100 kesmede bir
 * atış. Raporlardaki her sayı işlemcinin istisna anında verdiği değerdir.
 */
#include "arch.h"
#include "demo_text.h"
#include "keyboard.h"
#include "kprintf.h"
#include "ksym.h"
#include "recover.h"
#include "shell.h"
#include "string.h"
#include "timer.h"
#include "ui.h"

static const struct death {
    const char *kind;               /* arch_crash_test'e verilen ad */
    uint64_t vector;
    const char *code, *name, *what;
} deaths[] = {
    { "de",  0, "#DE", "SIFIRA BÖLME",      "42 / 0 hesaplaması istendi" },
    { "pf", 14, "#PF", "OLMAYAN ADRES",     "Hiçbir RAM'e bağlı olmayan bir adrese yazıldı" },
    { "ud",  6, "#UD", "GEÇERSİZ KOMUT",    "İşlemcinin tanımadığı bir komut çalıştırıldı" },
    { "gp", 13, "#GP", "GENEL KORUMA",      "64 bit kurallarına uymayan bir adres kullanıldı" },
};
#define DEATHS 4

#define GREEN   0x40FF80
#define DARK    0x050A08
#define ECG_X   20
#define ECG_Y   100
#define ECG_H   230
#define ECG_MAX 1240

static int trace[ECG_MAX];          /* Çizginin her x için yüksekliği */
static int trace_x;
static bool alive;
static uint32_t death_count;
static int graves[10];              /* Son 10 ölümün türü */
static uint64_t us_cycles;          /* 1 µs kaç TSC adımı */

/* ---------------- Kalp monitörü ---------------- */

/* Bir kalp atışının şekli; phase: atıştan beri geçen milisaniye. */
static int heartbeat(int phase)
{
    static const int8_t shape[] = {         /* 20 ms'lik adımlar: P, QRS, T dalgaları */
        0, 4, 9, 11, 9, 4, 0, 0, -8, 40, 88, 30, -34, -12, 0, 0, 0, 3, 8, 14, 18, 19, 16, 10, 4, 0
    };
    int i = phase / 20, last = (int)sizeof shape - 1;
    if (i >= last)
        return 0;
    return shape[i] + (shape[i + 1] - shape[i]) * (phase % 20) / 20;
}

/* Çizgiyi şimdiki zamana kadar ilerletir: 4 ms = 1 piksel. */
static void advance_trace(void)
{
    static uint64_t last_ms;
    uint64_t now = timer_uptime_ms();
    if (now - last_ms > 2000)
        last_ms = now;                      /* İlk çağrı */
    for (; last_ms + 4 <= now; last_ms += 4) {
        trace_x = (trace_x + 1) % (ui_w - 2 * ECG_X);
        trace[trace_x] = alive ? heartbeat((int)(last_ms % 1000)) : 0;
    }
    /* Atışta kısa bip, ölümde kesintisiz ses: hastane monitörü gibi. */
    if (!alive)
        arch_speaker_tone(66000);
    else if (now % 1000 >= 180 && now % 1000 < 260)
        arch_speaker_tone(88000);
    else
        arch_speaker_off();
}

static void draw_monitor(void)
{
    int w = ui_w - 2 * ECG_X, middle = ECG_Y + ECG_H * 6 / 10;
    uint32_t color = alive ? GREEN : 0xFF4040;
    ui_rect(ECG_X, ECG_Y, w, ECG_H, 0x08120E);
    for (int x = 0; x < w; x += 40)
        ui_rect(ECG_X + x, ECG_Y, 1, ECG_H, 0x12261C);
    for (int y = 0; y < ECG_H; y += 40)
        ui_rect(ECG_X, ECG_Y + y, w, 1, 0x12261C);
    for (int x = 1; x < w; x++) {
        int age = (trace_x - x + w) % w;            /* Kaç piksel önce çizildi */
        if (age > w - 30)
            continue;                               /* Kalemin önündeki boşluk */
        int a = middle - trace[x - 1], b = middle - trace[x];
        int top = a < b ? a : b, height = (a < b ? b - a : a - b) + 3;
        ui_rect(ECG_X + x, top, 2, height, ui_mix(color, 0x08120E, age * 200 / w));
    }
    ui_rect(ECG_X + trace_x - 2, middle - trace[trace_x] - 3, 7, 7, 0xFFFFFF);
}

static void draw_graves(void)
{
    int shown = death_count < 10 ? (int)death_count : 10;
    for (int i = 0; i < shown; i++) {
        uint32_t number = death_count - (uint32_t)(shown - 1 - i);
        int x = 24 + i * 124, y = ui_h - 210;
        const struct death *death = &deaths[graves[(number - 1) % 10]];
        ui_rect(x + 12, y, 90, 12, 0x5A6470);           /* Mezar taşı */
        ui_rect(x + 4, y + 8, 106, 112, 0x5A6470);
        ui_rect(x - 4, y + 120, 122, 8, 0x2A5A34);
        ui_textf(x + 14, y + 14, 1, 0xC8D0D8, "%u. ölüm", number);
        ui_text(x + 30, y + 42, 2, 0x101418, death->code);
        ui_textf(x + 14, y + 92, 1, 0x202830, "vektör %llu",
                 (unsigned long long)death->vector);
    }
}

static void draw_screen(const char *headline, const char *hint)
{
    advance_trace();
    ui_clear(DARK);
    ui_text(20, 20, 3, alive ? GREEN : 0xFF4040, headline);
    ui_text(20, 76, 1, 0x6A8A78, "Her atış = 100 zamanlayıcı kesmesi (IRQ0)");
    ui_textf(ui_w - 330, 20, 3, 0xFFFFFF, "ÖLÜM: %u", death_count);
    ui_textf(ui_w - 330, 76, 1, 0x6A8A78, "Açılıştan beri %llu kesme",
             (unsigned long long)timer_ticks());
    draw_monitor();
    draw_graves();
    ui_text(20, ui_h - 34, 1, 0xB0C4DE, hint);
}

/* ---------------- Ölmek ve dirilmek ---------------- */

static void crash(void *kind)
{
    arch_crash_test(kind);
}

static bool die(int kind, struct recover_report *r)
{
    if (recover_try(crash, (void *)deaths[kind].kind, r) || r->vector != deaths[kind].vector)
        return false;                       /* Beklenen istisna olmadı */
    graves[death_count++ % 10] = kind;
    return true;
}

/* Kırmızı rapor ekranı: işlemcinin istisna anında verdiği bilgiler. */
static void draw_report(int kind, const struct recover_report *r)
{
    const struct death *d = &deaths[kind];
    int x = 90, y = 356;
    ui_rect(60, y - 10, ui_w - 120, 200, 0x8A0E14);
    ui_frame(60, y - 10, ui_w - 120, 200, 3, 0xFF5055);
    ui_textf(x, y, 3, 0xFFFFFF, "%s  %s", d->code, d->name);
    ui_text(x, y + 58, 1, 0xFFC8C8, d->what);

    uint64_t offset = 0;
    const char *function = ksym_lookup(r->rip, &offset);
    ui_textf(x, y + 84, 1, 0xFFFFFF, "Öldüğü komut  : 0x%llx  %s+0x%llx", (unsigned long long)r->rip,
             function ? function : "?", (unsigned long long)offset);
    ui_textf(x, y + 104, 1, 0xFFFFFF, "Hata kodu     : 0x%llx", (unsigned long long)r->error_code);
    if (r->vector == 14)
        ui_textf(x, y + 124, 1, 0xFFFFFF, "İstenen adres : 0x%016llx", (unsigned long long)r->address);
    ui_textf(x, y + 150, 1, 0xFFE640,
             "Dönüş adresi değiştirildi: işlemci hatalı komuta değil, kurtarma noktasına dönüyor.");
}

/* ms boyunca ekranı canlı tutar. Esc'ye basılırsa false; başka tuşu *key'e yazar. */
static bool wait_ms(uint32_t ms, const char *headline, const char *hint,
                    int kind, const struct recover_report *r, char *key)
{
    uint64_t end = timer_uptime_ms() + ms;
    do {
        draw_screen(headline, hint);
        if (r)
            draw_report(kind, r);
        ui_present();
        keyboard_poll();
        struct key_event ev;
        while (keyboard_read_event(&ev)) {
            if (ev.code == KEY_ESC)
                return false;
            if (ev.code == KEY_CHAR && key)
                *key = ev.text[0];
        }
        arch_wait_for_interrupt();
    } while (timer_uptime_ms() < end);
    return true;
}

static bool show_death(int kind)
{
    struct recover_report r;
    char line[128];
    if (!die(kind, &r)) {
        demo_serial_line("Ölümsüz: beklenen istisna olmadı");
        return false;
    }
    /* Buraya geldiysek çoktan dirildik. Yavaş gösterimde önce ölümü, sonra dirilişi anlat. */
    ksnprintf(line, sizeof line, "Ölüm %u: %s %s, dirildi", death_count, deaths[kind].code,
              deaths[kind].name);
    demo_serial_line(line);
    alive = false;
    if (!wait_ms(1300, "ÇEKİRDEK ÖLDÜ",
                 "Yavaş gösterim: aslında çoktan dirildi, yoksa bu yazıyı kim çizecekti?   Esc: çık",
                 kind, &r, NULL))
        return false;
    alive = true;
    uint64_t ns = r.cycles * 1000 / us_cycles;
    ksnprintf(line, sizeof line, "DİRİLDİ: %llu.%llu µs SONRA", (unsigned long long)(ns / 1000),
              (unsigned long long)(ns % 1000 / 100));
    return wait_ms(1500, line, "Süre işlemcinin sayacıyla ölçüldü.   Esc: çık", kind, NULL, NULL);
}

/* 1000 kez öl. Süreye yalnızca ölüp dirilmek girer, çizim girmez. */
static void massacre(char *line, size_t size)
{
    uint64_t cycles = 0;
    uint32_t count = 0;
    for (int batch = 0; batch < 20; batch++) {
        for (int i = 0; i < 50; i++) {
            struct recover_report r;
            if (die((int)(count % DEATHS), &r)) {
                cycles += r.cycles;
                count++;
            }
        }
        draw_screen("ÖLÜYOR, DİRİLİYOR...", "");
        ui_present();
    }
    uint64_t us = cycles / us_cycles + 1;
    ksnprintf(line, size, "%u ÖLÜM: SANİYEDE %llu", count,
              (unsigned long long)(count * 1000000ull / us));
    demo_serial_line(line);
}

static void command_olumsuz(const struct command_args *args)
{
    if (args->argc != 1) {
        kprintf("Kullanım: ölümsüz\n");
        return;
    }
    if (timer_hz() == 0) {
        kprintf("Bu gösterim zamanlayıcı kesmesi ister.\n");
        return;
    }
    if (!ui_begin())
        return;
    us_cycles = arch_cycles_per_second() / 1000000;
    memset(trace, 0, sizeof trace);
    death_count = 0;
    alive = true;

    static const char menu[] =
        "1: sıfıra böl   2: olmayan adres   3: geçersiz komut   4: genel koruma   B: BİN KEZ ÖL   Esc: çık";
    char headline[96] = "ÇEKİRDEK YAŞIYOR";
    bool running = wait_ms(2200, headline, "Birazdan bilerek öldürülecek.", 0, NULL, NULL);
    for (int kind = 0; running && kind < 3; kind++)
        running = show_death(kind);
    if (running)
        ksnprintf(headline, sizeof headline, "%u KEZ ÖLDÜM, HÂLÂ BURADAYIM", death_count);
    while (running) {
        char key = 0;
        running = wait_ms(1, headline, menu, 0, NULL, &key);
        if (key >= '1' && key <= '4') {
            running = running && show_death(key - '1');
            ksnprintf(headline, sizeof headline, "%u KEZ ÖLDÜM, HÂLÂ BURADAYIM", death_count);
        } else if (key == 'b' || key == 'B') {
            massacre(headline, sizeof headline);
        }
    }

    arch_speaker_off();
    ui_end();
    kprintf("%u kez öldüm, hâlâ buradayım.\n", death_count);
}

SHELL_COMMAND(olumsuz, "ölümsüz", command_olumsuz, "Çekirdeği defalarca çökertir, her seferinde diriltir.");
