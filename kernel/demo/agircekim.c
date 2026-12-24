/*
 * agircekim.c — "ağırçekim" komutu: işlemci bir harf çizerken her komuttan sonra durdurulur.
 *
 * İzlenen iş draw_letter: fontta harfi bulur, 8x16 pikseli tek tek canvas[]'a yazar.
 * Ekrandaki her şey (register'lar, makine kodu, fonksiyon adı) durdurulan işlemciden okunur.
 */
#include "arch.h"
#include "demo_text.h"
#include "font.h"
#include "keyboard.h"
#include "kprintf.h"
#include "ksym.h"
#include "shell.h"
#include "step.h"
#include "string.h"
#include "ui.h"
#include "utf8.h"

/* ---------------- İzlenen kod ----------------
 * noipa: derleyici bu fonksiyonları birbirinin içine gömmesin, adları görünsün. */
static volatile uint8_t canvas[16][8];

static __attribute__((noipa)) void put_pixel(int x, int y)
{
    canvas[y][x] = 1;
}

static __attribute__((noipa)) void draw_letter(void *codepoint)
{
    const uint8_t *bits = font_glyph_bitmap(font_glyph_index(*(const uint32_t *)codepoint));
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 8; x++)
            if (bits[y] & (0x80 >> x))
                put_pixel(x, y);
}

/* ---------------- Gözlemci ---------------- */

#define HISTORY   26
#define MAX_STEPS 8192
#define FUNCTIONS 8

static const uint32_t palette[FUNCTIONS] = {
    0x40E0FF, 0xFFB040, 0x60FF80, 0xFF70C0, 0xFFE640, 0xA080FF, 0xFF6050, 0xC0C0C0
};

static struct executed { uint64_t pc; int length; uint8_t function; } history[HISTORY];
static const char *functions[FUNCTIONS];
static int function_count;
static uint8_t timeline[MAX_STEPS];         /* Her komut hangi fonksiyondaydı */
static struct step_state current, before;   /* Son komuttan sonra ve önce */
static int steps, total;                    /* Çalışan komut, işin toplamı */

static bool automatic, quit;
static int budget;                          /* Elle ilerlerken kalan komut hakkı */
static uint32_t next_letter;                /* Çizim sırasında basılan yeni harf */
static uint64_t auto_start, begin, last_space, normal_cycles, ms_cycles;
static int auto_base;

static uint8_t function_id(uint64_t pc)
{
    uint64_t offset;
    const char *name = ksym_lookup(pc, &offset);
    for (int i = 0; i < function_count; i++)
        if (functions[i] == name)
            return (uint8_t)i;
    if (function_count == FUNCTIONS || !name)
        return FUNCTIONS - 1;
    functions[function_count] = name;
    return (uint8_t)function_count++;
}

/* Az önce çalışan komutu kayda geçirir. */
static void record(const struct step_state *now)
{
    const char *name, *meaning;
    int length = step_describe(current.pc, &name, &meaning);
    if (length == 0)                        /* Atlama yok: bir sonraki komut hemen arkasında */
        length = (int)(now->pc - current.pc);
    struct executed *e = &history[steps % HISTORY];
    e->pc = current.pc;
    e->length = length;
    e->function = function_id(current.pc);
    if (steps < MAX_STEPS)
        timeline[steps] = e->function;
    steps++;
}

/* ---------------- Çizim ---------------- */

static void draw_history(void)
{
    int shown = steps < HISTORY ? steps : HISTORY;
    for (int i = 0; i < shown; i++) {
        const struct executed *e = &history[(steps - shown + i) % HISTORY];
        const char *name, *meaning;
        step_describe(e->pc, &name, &meaning);
        int y = 124 + i * 20;
        bool last = i == shown - 1;
        uint32_t color = last ? 0xFFFFFF : ui_mix(0x203040, palette[e->function], 60 + i * 160 / shown);
        if (last)
            ui_rect(12, y - 2, 476, 20, 0x23406A);
        char bytes[3 * 8 + 1] = "";
        for (int b = 0; b < e->length && b < 8; b++)
            ksnprintf(bytes + 3 * b, 4, "%02x ", ((const uint8_t *)(uintptr_t)e->pc)[b]);
        ui_textf(20, y, 1, color, "%06llx  %-24s", (unsigned long long)e->pc, bytes);
        ui_text(284, y, 1, color, name);
        ui_text(340, y, 1, color, meaning);
    }
}

static void draw_registers(void)
{
    for (int i = 0; i < STEP_REGS; i++) {
        bool changed = steps > 0 && current.regs[i] != before.regs[i];
        int y = 92 + i * 34;
        if (changed)
            ui_rect(806, y - 2, 460, 34, 0x7A5A10);
        ui_text(816, y, 2, changed ? 0xFFFFFF : 0x7088B0, step_reg_names[i]);
        ui_textf(880, y, 2, changed ? 0xFFFF80 : 0xB0C4DE, "%016llx",
                 (unsigned long long)current.regs[i]);
    }
    static const struct { const char *name; int bit; } bits[] = {
        { "ZF sıfır", 6 }, { "SF eksi", 7 }, { "CF elde", 0 }, { "OF taşma", 11 }, { "TF TEK ADIM", 8 },
    };
    int x = 816;
    for (int i = 0; i < 5; i++) {
        bool on = current.flags & (1u << bits[i].bit);
        x = ui_text(x, 642, 1, !on ? 0x405070 : bits[i].bit == 8 ? 0xFF5050 : 0x60FF80, bits[i].name) + 14;
    }
}

static void draw_canvas(void)
{
    const int size = 32, x0 = 516, y0 = 124;
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 8; x++)
            ui_rect(x0 + x * size, y0 + y * size, size - 2, size - 2,
                    canvas[y][x] ? 0xFFF080 : 0x141C2C);
}

static void draw_timeline(void)
{
    int w = ui_w - 40, y = 676;
    ui_rect(20, y, w, 26, 0x141C2C);
    for (int x = 0; x < w; x++) {
        int i = x * total / w;
        if (i < steps && i < MAX_STEPS)
            ui_rect(20 + x, y, 1, 26, palette[timeline[i]]);
    }
    int x = 20;
    for (int i = 0; i < function_count; i++)
        x = ui_text(x, y + 32, 1, palette[i], functions[i]) + 20;
}

static void draw_frame(const char *status)
{
    ui_clear(0x080C14);
    ui_text(20, 12, 2, 0xFFFFFF, "AĞIR ÇEKİM");
    ui_text(200, 12, 1, 0xB0C4DE, "İşlemci bir harf çiziyor ve HER KOMUTTAN SONRA durduruluyor.");
    ui_text(200, 32, 1, 0x7088B0, "Baytlar gerçek makine kodu, sayılar işlemcinin o andaki register'ları.");
    if (steps > 0) {
        uint8_t f = history[(steps - 1) % HISTORY].function;
        ui_text(20, 76, 2, palette[f], functions[f]);
    }
    draw_history();
    draw_canvas();
    draw_registers();
    draw_timeline();

    ui_textf(20, 734, 2, 0xFFFFFF, "KOMUT %d / %d", steps, total);
    /* Aynı iş normal hızda ne kadar sürdü, biz ne kadar yavaşlattık? */
    uint64_t normal = normal_cycles * (uint64_t)(steps ? steps : 1) / (uint64_t)total + 1;
    uint64_t ns = normal_cycles * 1000 / (ms_cycles / 1000);
    ui_textf(400, 734, 2, 0xFFE640, "%llu KAT YAVAŞ", (unsigned long long)((arch_cycles() - begin) / normal));
    ui_textf(816, 742, 1, 0xB0C4DE, "Bu harf normal hızda %llu.%llu mikrosaniyede çizildi.",
             (unsigned long long)(ns / 1000), (unsigned long long)(ns % 1000 / 100));
    ui_text(20, 774, 1, 0x7088B0, status);
    ui_present();
}

/* ---------------- Akış ---------------- */

static void handle_keys(void)
{
    keyboard_poll();
    struct key_event ev;
    while (keyboard_read_event(&ev)) {
        if (ev.code == KEY_ESC) {
            quit = true;
        } else if (ev.code == KEY_ENTER) {
            automatic = !automatic;
            auto_start = arch_cycles();
            auto_base = steps;
        } else if (ev.code == KEY_CHAR && ev.text[0] == ' ') {
            /* Tuş basılı tutulunca klavye aynı kodu tekrar tekrar yollar: ardışık
             * boşluklar sıklaşınca her birinde daha çok komut ilerle. */
            uint64_t now = arch_cycles();
            static int burst;
            burst = now - last_space < 150 * ms_cycles ? (burst < 32 ? burst + 1 : burst) : 1;
            last_space = now;
            automatic = false;
            budget += burst;
        } else if (ev.code == KEY_CHAR) {
            uint32_t cp[2];
            struct utf8_decoder d = { 0 };
            for (const char *p = ev.text; *p; p++)
                if (utf8_feed(&d, (uint8_t)*p, cp) > 0)
                    next_letter = cp[0];
        }
    }
}

/* Kendi kendine akarken şu ana kadar kaç komut çalışmış olmalı? Zamanın küpüyle artar:
 * ilk saniyelerde komutlar tek tek seçilir, sonra akar. */
static int auto_target(void)
{
    uint64_t ms = (arch_cycles() - auto_start) / ms_cycles;
    if (ms > 11000)
        return total + 1;
    return auto_base + 1 + (int)((uint64_t)total * (ms * ms * ms / 1000) / (1331000000ull));
}

/* Her komuttan sonra #DB istisnasının içinden çağrılır. */
static bool on_step(const struct step_state *s)
{
    static uint64_t last_frame;
    if (steps == 0 && current.pc == 0) {
        current = before = *s;              /* İlk çağrı: henüz komut çalışmadı */
    } else {
        record(s);
        before = current;
        current = *s;
    }

    for (;;) {
        bool go = automatic ? steps < auto_target() : budget > 0;
        if (go && arch_cycles() - last_frame < 16 * ms_cycles)
            break;
        draw_frame("Boşluk: tek komut (basılı tut: ak)    Enter: kendi aksın / dur    "
                   "Harf: onu çiz    Esc: çık");
        last_frame = arch_cycles();
        handle_keys();
        if (quit || next_letter)
            return false;
        if (go)
            break;
        arch_wait_for_interrupt();
    }
    if (!automatic)
        budget--;
    return true;
}

static bool count_only(const struct step_state *s)
{
    (void)s;
    total++;
    return true;
}

static void clear_canvas(void)
{
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 8; x++)
            canvas[y][x] = 0;
}

static void trace_letter(uint32_t letter)
{
    /* Önce normal hızda, sonra sessizce sayarak: süre ve toplam komut gerçek ölçüm. */
    normal_cycles = ~0ull;
    for (int i = 0; i < 5; i++) {
        uint64_t start = arch_cycles();
        draw_letter(&letter);
        uint64_t cycles = arch_cycles() - start;
        if (cycles < normal_cycles)
            normal_cycles = cycles;
    }
    total = -1;                             /* n komut için n + 1 çağrı gelir */
    step_run(draw_letter, &letter, count_only);

    clear_canvas();
    memset(&current, 0, sizeof current);
    steps = function_count = budget = auto_base = 0;
    next_letter = 0;
    automatic = true;
    auto_start = begin = arch_cycles();
    step_run(draw_letter, &letter, on_step);

    if (quit || next_letter)
        return;
    char line[200];
    int n = ksnprintf(line, sizeof line, "Ağırçekim: %d komut (sayım %d), sıra:", steps, total);
    for (int i = 0; i < function_count && n < (int)sizeof line; i++)
        n += ksnprintf(line + n, sizeof line - (size_t)n, "%s %s", i ? " >" : "", functions[i]);
    demo_serial_line(line);
}

static void command_agircekim(const struct command_args *args)
{
    if (args->argc != 1) {
        kprintf("Kullanım: ağırçekim\n");
        return;
    }
    if (font_width() != 8 || font_height() != 16) {
        kprintf("Bu gösterim 8x16 font ister.\n");
        return;
    }
    if (!ui_begin())
        return;
    ms_cycles = arch_cycles_per_second() / 1000;
    quit = false;
    uint32_t letter = 0x15E;                /* Ş */
    while (!quit) {
        trace_letter(letter);
        while (!quit && !next_letter) {     /* Bitti: yeni harf bekle */
            draw_frame("HARF TAMAM.  Bir harfe bas: onu çizerken izle.    Esc: çık");
            arch_wait_for_interrupt();
            handle_keys();
        }
        letter = next_letter;
    }
    ui_end();
    kprintf("İşlemci yeniden tam hızda.\n");
}

SHELL_COMMAND(agircekim, "ağırçekim", command_agircekim,
              "İşlemciyi komut komut durdurup bir harf çizdirir.");
