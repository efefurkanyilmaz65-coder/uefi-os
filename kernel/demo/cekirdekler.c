/*
 * cekirdekler.c — "çekirdekler" komutu: uyuyan çekirdekleri uyandır, birlikte çizdir.
 *
 * Çizilen şey Mandelbrot kümesi: her piksel için z = z² + c tekrarlanır, bol hesap ister.
 * Resim küçük karolara bölünür; boşta kalan çekirdek sıradaki karoyu alır. Karonun
 * rengi onu hangi çekirdeğin çizdiğini gösterir.
 *
 * Çekirdekte kayan nokta yok: sayılar 64 bitlik sabit noktalı, 2^56 = 1,0.
 */
#include "arch.h"
#include "demo.h"
#include "demo_text.h"
#include "fb.h"
#include "keyboard.h"
#include "kprintf.h"
#include "shell.h"
#include "smp.h"
#include "timer.h"
#include "ui.h"

#define ONE    (1ll << 56)
#define TOP    170                      /* Fraktalın başladığı satır */
#define HEIGHT 560
#define TILE   40
/* Yakınlaşılan nokta: "denizatı vadisi", -0,743643887 + 0,131825904i */
#define TARGET_X (-53585189320909768ll)
#define TARGET_Y (9499057488910446ll)

static const uint32_t core_colors[8] = {
    0xFF5A5A, 0x4FC3FF, 0x6BE675, 0xFFC947, 0xC98BFF, 0xFF8AD0, 0x5CF0D8, 0xFF9A4D
};

static int core_count, awake_count;
static uint64_t wake_us[SMP_MAX_CORES];         /* 0 = uyuyor */
static struct { int cores; uint64_t us; } results[8];
static int result_count;

/* Çekirdeklerin ortak işi */
static struct {
    int64_t center_x, center_y, step;           /* step: iki piksel arası */
    int limit;                                  /* En çok kaç tekrar */
    int block;                                  /* Bir nokta kaç piksel (1 = tam çözünürlük) */
    bool to_screen;                             /* true: doğrudan ekrana, false: demo_frame'e */
    int next;                                   /* Sıradaki karo */
    int tiles[SMP_MAX_CORES];                   /* Her çekirdeğin çizdiği karo sayısı */
} work;
static uint32_t rainbow[256];

static int escape_time(int64_t cx, int64_t cy, int limit)
{
    int64_t x = 0, y = 0;
    for (int i = 0; i < limit; i++) {
        int64_t x2 = (int64_t)((__int128)x * x >> 56), y2 = (int64_t)((__int128)y * y >> 56);
        if (x2 + y2 > 4 * ONE)
            return i;
        y = (int64_t)((__int128)x * y >> 55) + cy;      /* 2xy + cy */
        x = x2 - y2 + cx;
    }
    return limit;
}

static uint32_t pixel_color(int n, int core)
{
    if (n >= work.limit)
        return 0;
    if (work.to_screen)                         /* Yarışta: kim çizdiyse onun rengi */
        return ui_mix(0x080810, core_colors[core % 8], 50 + (n * 9) % 206);
    return rainbow[n * 5 & 255];
}

/* Her çekirdekte aynı anda çalışır. Karo sırası atomik artırılır: ikisi aynısını alamaz. */
static void draw_tiles(int core)
{
    uint32_t row[TILE];
    int columns = ui_w / TILE, total = columns * (HEIGHT / TILE), t;
    work.tiles[core] = 0;
    while ((t = __atomic_fetch_add(&work.next, 1, __ATOMIC_RELAXED)) < total) {
        int x0 = t % columns * TILE, y0 = t / columns * TILE;
        for (int y = 0; y < TILE; y += work.block) {
            int64_t cy = work.center_y + (y0 + y - HEIGHT / 2) * work.step;
            for (int x = 0; x < TILE; x += work.block) {
                int64_t cx = work.center_x + (x0 + x - ui_w / 2) * work.step;
                uint32_t color = pixel_color(escape_time(cx, cy, work.limit), core);
                for (int i = 0; i < work.block; i++)
                    row[x + i] = color;
            }
            for (int i = 0; i < work.block; i++) {
                if (work.to_screen)
                    fb_present((fb_width() - (uint32_t)ui_w) / 2 + (uint32_t)x0,
                               (fb_height() - (uint32_t)ui_h) / 2 + (uint32_t)(TOP + y0 + y + i),
                               TILE, 1, row, TILE);
                else
                    for (int x = 0; x < TILE; x++)
                        demo_frame[(TOP + y0 + y + i) * DEMO_MAX_W + x0 + x] = row[x];
            }
        }
        work.tiles[core]++;
    }
}

/* Ortak işi cores çekirdekle yapar, süreyi mikrosaniye olarak döner. */
static uint64_t render(int cores)
{
    work.next = 0;
    uint64_t start = arch_cycles();
    smp_run(draw_tiles, cores);
    return (arch_cycles() - start) / (arch_cycles_per_second() / 1000000);
}

/* ---------------- Arayüz ---------------- */

/* Yalnızca üst ve alt şeridi ekrana gönderir; ortayı çekirdekler çiziyor. */
static void present_bars(void)
{
    uint32_t x = (fb_width() - (uint32_t)ui_w) / 2, y = (fb_height() - (uint32_t)ui_h) / 2;
    uint32_t bottom = TOP + HEIGHT;
    fb_present(x, y, (uint32_t)ui_w, TOP, demo_frame, DEMO_MAX_W);
    fb_present(x, y + bottom, (uint32_t)ui_w, (uint32_t)ui_h - bottom,
               &demo_frame[bottom * DEMO_MAX_W], DEMO_MAX_W);
}

static void draw_bars(const char *title, const char *hint, int active)
{
    ui_rect(0, 0, ui_w, TOP, 0x080A12);
    ui_rect(0, TOP + HEIGHT, ui_w, ui_h - TOP - HEIGHT, 0x080A12);
    ui_text(20, 12, 2, 0xFFFFFF, title);

    /* Her çekirdek bir kutu */
    int w = (ui_w - 40) / core_count;
    if (w > 150)
        w = 150;
    for (int i = 0; i < core_count; i++) {
        int x = 20 + i * w;
        bool on = i == 0 || wake_us[i];
        uint32_t color = on ? core_colors[i % 8] : 0x303848;
        ui_rect(x, 56, w - 8, 84, on && i < active ? ui_mix(0, color, 110) : 0x10141E);
        ui_frame(x, 56, w - 8, 84, 2, color);
        ui_textf(x + 8, 62, w >= 60 ? 2 : 1, on ? 0xFFFFFF : 0x506080, "%d", i);
        if (w < 100)
            continue;
        ui_text(x + 8, 98, 1, color, i == 0 ? (w < 120 ? "ana" : "ana çekirdek") : on ? "UYANDI" : "zzz...");
        if (i > 0 && on)
            ui_textf(x + 8, 116, 1, 0xB0C4DE, "%llu µs'de", (unsigned long long)wake_us[i]);
        else if (i > 0)
            ui_textf(x + 8, 116, 1, 0x506080, "APIC %u", smp_apic_id(i));
    }

    int x = 20, y = TOP + HEIGHT + 8;
    for (int i = 0; i < result_count; i++) {
        uint64_t us = results[i].us ? results[i].us : 1;
        uint64_t speedup = (results[0].us * 10 + us / 2) / us;      /* Yuvarla */
        char line[64];
        ksnprintf(line, sizeof line, "%d çekirdek %llu ms: %llu,%llux", results[i].cores,
                  (unsigned long long)(results[i].us / 1000),
                  (unsigned long long)(speedup / 10), (unsigned long long)(speedup % 10));
        x = ui_text(x, y, 1, i == result_count - 1 ? 0xFFE640 : 0xB0C4DE, line) + 28;
    }
    ui_text(20, ui_h - 34, 1, 0x7088B0, hint);
    ui_textf(ui_w - 420, ui_h - 34, 1, 0x7088B0, "Ortam: %s", arch_machine_name());
}

static void set_view(int64_t x, int64_t y, int64_t step, int limit, int block, bool to_screen)
{
    work.center_x = x;
    work.center_y = y;
    work.step = step;
    work.limit = limit;
    work.block = block;
    work.to_screen = to_screen;
}

/* ---------------- Sahneler ---------------- */

/* 1: Çekirdekleri tek tek uyandır. */
static void wake_all(void)
{
    char title[96];
    ui_clear(0x080A12);
    ksnprintf(title, sizeof title, "BU BİLGİSAYARDA %d ÇEKİRDEK VAR. %d TANESİ UYUYOR.",
              core_count, core_count - 1);
    draw_bars(title, "Birazdan her birine bir uyandırma kesmesi gönderilecek.", 1);
    ui_present();
    timer_sleep_ms(1500);
    for (int i = 1; i < core_count; i++) {
        uint64_t cycles;
        if (smp_wake(i, &cycles)) {
            wake_us[i] = cycles / (arch_cycles_per_second() / 1000000) + 1;
            /* smp_run ilk n çekirdeği kullanır: arada uyanmayan varsa orada dur. */
            if (awake_count == i)
                awake_count++;
        }
        arch_speaker_tone(30000 + (uint32_t)i * 6000);
        ksnprintf(title, sizeof title, "ÇEKİRDEK %d UYANDI", i);
        draw_bars(wake_us[i] ? title : "BİR ÇEKİRDEK CEVAP VERMEDİ",
                  "16 bit gerçek kipte uyandı, kendi kodumuzla 64 bit moda geçti.", 1);
        ui_present();
        timer_sleep_ms(core_count > 8 ? 120 : 350);
    }
    arch_speaker_off();
}

/* 2: Aynı resmi artan sayıda çekirdekle çiz ve süreyi ölç. */
static void race(void)
{
    char title[96], log[160];
    for (int cores = 1; cores <= awake_count && result_count < 8;) {
        ksnprintf(title, sizeof title, "AYNI RESİM, %d ÇEKİRDEK", cores);
        draw_bars(title, "Her karo onu çizen çekirdeğin renginde. Süre yalnızca çizimi kapsar.", cores);
        ui_rect(0, TOP, ui_w, HEIGHT, 0);
        ui_present();
        timer_sleep_ms(300);
        set_view(-ONE / 2, 0, ONE / 300, 160, 1, true);
        results[result_count].cores = cores;
        results[result_count++].us = render(cores);

        int n = ksnprintf(log, sizeof log, "Çekirdekler: %d ile %llu us, karolar:", cores,
                          (unsigned long long)results[result_count - 1].us);
        for (int i = 0; i < cores && n < (int)sizeof log - 8; i++)
            n += ksnprintf(log + n, sizeof log - (size_t)n, " %d", work.tiles[i]);
        demo_serial_line(log);

        draw_bars(title, "Her karo onu çizen çekirdeğin renginde. Süre yalnızca çizimi kapsar.", cores);
        present_bars();
        timer_sleep_ms(1100);
        /* 1, 2, 4, 8 ... ve en son hepsi */
        cores = cores == awake_count ? cores + 1 : cores * 2 < awake_count ? cores * 2 : awake_count;
    }
}

/* 3: Fraktalın içine uçuş. Çekirdek sayısı canlı değiştirilir. */
static void flight(void)
{
    /* Hızlı bilgisayarda ince, yavaşta iri noktalarla çiz: tek çekirdekte kare en
     * çok ~40 ms sürsün ki çekirdek eklemenin farkı gözle görülsün. */
    int block = 1;
    while (block < 8 && results[0].us / (uint64_t)(block * block) > 40000)
        block *= 2;

    int cores = awake_count, frames = 0, fps = 0;
    uint64_t hz = arch_cycles_per_second(), start = arch_cycles(), second = start;
    char title[96];
    for (;;) {
        keyboard_poll();
        struct key_event ev;
        while (keyboard_read_event(&ev)) {
            if (ev.code == KEY_ESC)
                return;
            if ((ev.code == KEY_LEFT || ev.code == KEY_DOWN) && cores > 1)
                cores--;
            else if ((ev.code == KEY_RIGHT || ev.code == KEY_UP) && cores < awake_count)
                cores++;
        }

        /* Her saniye iki kat yakınlaş; 2^18 kattan sonra geri dön. */
        uint64_t t = (arch_cycles() - start) * 256 / hz % (36 * 256);
        if (t >= 18 * 256)
            t = 36 * 256 - 1 - t;
        int64_t step = (ONE / 300) >> (t / 256);
        step -= step / 2 * (int64_t)(t % 256) / 256;
        set_view(TARGET_X, TARGET_Y, step, 90 + (int)(t / 256) * 14, block, false);
        render(cores);

        frames++;
        uint64_t now = arch_cycles();
        if (now - second >= hz / 2) {
            fps = (int)((uint64_t)frames * hz / (now - second));
            frames = 0;
            second = now;
        }
        ksnprintf(title, sizeof title, "%d ÇEKİRDEK: SANİYEDE %d KARE   (%llu kat yakın)", cores, fps,
                  (unsigned long long)((ONE / 300) / step));
        draw_bars(title, "Sol / sağ ok: çekirdek azalt / artır, akıcılığa bak.    Esc: çık", cores);
        ui_present();
    }
}

static void command_cekirdekler(const struct command_args *args)
{
    if (args->argc != 1) {
        kprintf("Kullanım: çekirdekler\n");
        return;
    }
    core_count = smp_detect(args->bi);
    awake_count = 1;
    result_count = 0;
    for (int i = 0; i < SMP_MAX_CORES; i++)
        wake_us[i] = 0;
    kprintf("Bu bilgisayarda %d çekirdek var. APIC numaraları:", core_count);
    for (int i = 0; i < core_count; i++)
        kprintf(" %u", smp_apic_id(i));
    kprintf("\n");
    if (timer_hz() == 0) {
        kprintf("Uyandırmak için zamanlayıcı kesmesi gerekiyor.\n");
        return;
    }
    if (!ui_begin())
        return;

    static const uint32_t stops[5] = { 0x050830, 0x2060E0, 0xE8F8FF, 0xFFB020, 0x050830 };
    for (int i = 0; i < 256; i++)
        rainbow[i] = ui_mix(stops[i / 64], stops[i / 64 + 1], i % 64 * 4);

    wake_all();
    race();
    flight();
    smp_sleep();
    ui_end();
    kprintf("%d çekirdek uyandırıldı ve yeniden uyutuldu.\n", awake_count - 1);
    for (int i = 0; i < result_count; i++)
        kprintf("  %2d çekirdek: %llu ms\n", results[i].cores,
                (unsigned long long)(results[i].us / 1000));
}

SHELL_COMMAND(cekirdekler, "çekirdekler", command_cekirdekler,
              "Uyuyan işlemci çekirdeklerini uyandırıp fraktal çizdirir.");
