/*
 * hapishane.c — "hapishane" komutu: rastgele baytları program diye çalıştır.
 *
 * Önce bilerek yazılmış saldırılar denenir, sonra saniyede binlerce rastgele program
 * çalıştırılır. Hepsi kullanıcı kipinde (jail.h) ölür; çekirdek ayakta kalır.
 */
#include "arch.h"
#include "demo.h"
#include "demo_text.h"
#include "jail.h"
#include "keyboard.h"
#include "kprintf.h"
#include "shell.h"
#include "step.h"
#include "string.h"
#include "timer.h"
#include "ui.h"

#define BACK    0x0A0C14
#define CELL    8                       /* Duvardaki bir programın karesi */
#define WALL_X  20
#define WALL_Y  392
#define WALL_W  96
#define WALL_H  43

enum death { D_MEMORY, D_PRIVILEGE, D_INVALID, D_DIVIDE, D_FPU, D_END, D_LOOP, D_OTHER, DEATHS };
static const struct { const char *name; uint32_t color; } deaths[DEATHS] = {
    [D_MEMORY]    = { "Yasak belleğe dokundu (#PF)", 0xFF5A5A },
    [D_PRIVILEGE] = { "Yasak komut ya da adres (#GP)",   0xFFB13D },
    [D_INVALID]   = { "Anlamsız komut (#UD)",        0x8C7BFF },
    [D_DIVIDE]    = { "Bölme hatası (#DE)",          0xFF7AD9 },
    [D_FPU]       = { "Kapalı FPU'yu istedi (#NM)",  0x4FC3FF },
    [D_END]       = { "64 baytın sonuna vardı!",     0x6BE675 },
    [D_LOOP]      = { "Sonsuz döngü, zamanlayıcı kesti", 0xFFFFFF },
    [D_OTHER]     = { "Diğer",                       0x7088B0 },
};

static uint32_t counts[DEATHS], total;
static uint8_t wall[WALL_W * WALL_H];   /* 0 = boş, değilse ölüm nedeni + 1 */
static uint64_t random_state;

static enum death classify(const struct jail_result *r)
{
    switch (r->vector) {
    case 0:            return D_DIVIDE;
    case 6:            return D_INVALID;
    case 7:            return D_FPU;
    case 13:           return r->offset >= JAIL_CODE_SIZE && r->offset < 4096 ? D_END : D_PRIVILEGE;
    case 14:           return D_MEMORY;
    case JAIL_TIMEOUT: return D_LOOP;
    default:           return D_OTHER;
    }
}

static void random_program(uint8_t *code)
{
    for (int i = 0; i < JAIL_CODE_SIZE; i++) {      /* xorshift64 */
        random_state ^= random_state << 13;
        random_state ^= random_state >> 7;
        random_state ^= random_state << 17;
        code[i] = (uint8_t)(random_state >> 32);
    }
}

static void record(enum death d)
{
    counts[d]++;
    wall[total++ % (WALL_W * WALL_H)] = (uint8_t)(d + 1);
}

/* Çekirdeğin kodu ve sabitleri değişti mi? (FNV-1a sağlama toplamı) */
static uint64_t kernel_checksum(void)
{
    extern const uint8_t __kernel_start[], __data_start[];
    uint64_t h = 0xCBF29CE484222325ull;
    for (const uint8_t *p = __kernel_start; p < __data_start; p++)
        h = (h ^ *p) * 0x100000001B3ull;
    return h;
}

/* ms kadar bekler; Esc'e basılırsa false. */
static bool pause_ms(uint32_t ms)
{
    uint64_t end = timer_uptime_ms() + ms;
    while (timer_uptime_ms() < end) {
        keyboard_poll();
        struct key_event ev;
        while (keyboard_read_event(&ev))
            if (ev.code == KEY_ESC)
                return false;
        arch_wait_for_interrupt();
    }
    return true;
}

/* 1: Bilerek yazılmış saldırılar */
static bool attack_scene(void)
{
    ui_clear(BACK);
    ui_text(20, 24, 3, 0xFFFFFF, "HAPİSHANE");
    ui_text(20, 84, 1, 0x90A4C0,
            "Bu programlar bilgisayara gerçekten zarar vermeye çalışıyor. Kullanıcı kipinde (halka 3) çalıştırıyoruz.");
    ui_present();
    if (!pause_ms(900))
        return false;
    for (int i = 0; i < jail_attack_count; i++) {
        const struct jail_attack *a = &jail_attacks[i];
        int y = 140 + i * 92;
        ui_text(40, y, 2, 0xFFE640, a->goal);
        for (int b = 0; b < a->size; b++)
            ui_textf(40 + b * 24, y + 40, 1, 0x70D0A0, "%02x", a->code[b]);
        ui_present();
        if (!pause_ms(450))
            return false;
        struct jail_result r;
        jail_run(a->code, a->size, false, &r);
        enum death d = classify(&r);
        ui_text(620, y, 2, 0x6BE675, "ENGELLENDİ");
        ui_text(620, y + 40, 1, deaths[d].color, deaths[d].name);
        ui_present();
        char line[128];
        ksnprintf(line, sizeof line, "Hapishane: %s -> %d", a->goal, r.vector);
        demo_serial_line(line);
        if (!pause_ms(450))
            return false;
    }
    ui_text(40, 140 + jail_attack_count * 92, 2, 0xFFFFFF, "Şimdi baytları rastgele seçelim...");
    ui_present();
    return pause_ms(1500);
}

/* Sağ taraf: tek bir program, izlenerek çalıştırılmış */
static void draw_specimen(const uint8_t *code, const struct jail_result *r)
{
    int x = 820;
    ui_text(x, 132, 1, 0xFFE640, "SON PROGRAM: 64 RASTGELE BAYT");
    for (int i = 0; i < JAIL_CODE_SIZE; i++) {
        bool ran = false;
        for (int t = 0; t < r->trace_count; t++)
            ran |= r->trace[t] == i;
        int bx = x + i % 16 * 26, by = 156 + i / 16 * 20;
        if (ran)
            ui_rect(bx - 3, by - 1, 24, 18, 0x205038);
        ui_textf(bx, by, 1, ran ? 0xFFFFFF : 0x60708C, "%02x", code[i]);
    }
    ui_text(x, 250, 1, 0xFFE640, "İŞLEMCİNİN ANLADIĞI KOMUTLAR");
    for (int t = 0; t < r->trace_count; t++) {
        const char *name, *meaning;
        bool fatal = (uint64_t)t == r->steps;       /* Öldüren komut kırmızı */
        step_describe((uintptr_t)&code[r->trace[t]], &name, &meaning);
        ui_textf(x, 274 + t * 18, 1, 0x70D0A0, "%2d. bayt", r->trace[t]);
        ui_text(x + 90, 274 + t * 18, 1, fatal ? 0xFF5A5A : 0xFFFFFF, name[0] == '?' ? "(nadir bir komut)" : name);
        ui_text(x + 170, 274 + t * 18, 1, 0x90A4C0, name[0] == '?' ? "" : meaning);
    }
    enum death d = classify(r);
    ui_textf(x, 712, 1, 0xFFFFFF, "%llu komut yaşadı.", (unsigned long long)r->steps);
    ui_text(x + 170, 712, 1, deaths[d].color, deaths[d].name);
    if (d == D_MEMORY)
        ui_textf(x, 730, 1, 0x90A4C0, "İstediği adres: 0x%llx", (unsigned long long)r->address);
}

static void draw_stats(uint32_t rate, bool intact)
{
    ui_text(20, 12, 1, 0x90A4C0, "RASTGELE BAYTLARDAN OLUŞAN PROGRAM ÇALIŞTI VE ÖLDÜ");
    ui_textf(20, 30, 4, 0xFFFFFF, "%u", total);
    ui_textf(820, 24, 2, intact ? 0x6BE675 : 0xFF4040, intact ? "ÇEKİRDEK AYAKTA" : "ÇEKİRDEK DEĞİŞTİ!");
    ui_text(820, 62, 1, 0x90A4C0, intact ? "Kodunun sağlama toplamı baştakiyle aynı." : "Sağlama toplamı tutmuyor!");
    ui_textf(820, 82, 1, 0x90A4C0, "Saniyede %u program", rate);

    uint32_t biggest = 1;
    for (int i = 0; i < DEATHS; i++)
        if (counts[i] > biggest)
            biggest = counts[i];
    for (int i = 0; i < DEATHS; i++) {
        int y = 132 + i * 30;
        ui_text(20, y, 1, deaths[i].color, deaths[i].name);
        int w = (int)((uint64_t)counts[i] * 360 / biggest);
        ui_rect(300, y, w > 0 || counts[i] == 0 ? w : 1, 16, deaths[i].color);
        ui_textf(308 + w, y, 1, 0xFFFFFF, "%u  (%%%u,%u)", counts[i],
                 (uint32_t)((uint64_t)counts[i] * 100 / (total ? total : 1)),
                 (uint32_t)((uint64_t)counts[i] * 1000 / (total ? total : 1) % 10));
    }

    ui_text(WALL_X, WALL_Y - 20, 1, 0x90A4C0, "Her kare bir program, rengi ölüm nedeni:");
    for (int i = 0; i < WALL_W * WALL_H; i++)
        if (wall[i])
            ui_rect(WALL_X + i % WALL_W * CELL, WALL_Y + i / WALL_W * CELL, CELL - 1, CELL - 1,
                    deaths[wall[i] - 1].color);
}

/* 2: Rastgele programlar */
static bool random_scene(uint64_t checksum)
{
    uint8_t code[JAIL_CODE_SIZE];
    static uint8_t shown[JAIL_CODE_SIZE + 16];  /* Sağda duran program; son komut taşabilir */
    struct jail_result r, specimen;
    uint64_t shown_at = 0, checked_at = 0, hz = arch_cycles_per_second();
    uint32_t rate = 0;
    bool intact = true, paused = false, next = true;
    for (;;) {
        keyboard_poll();
        struct key_event ev;
        while (keyboard_read_event(&ev)) {
            if (ev.code == KEY_ESC)
                return intact && kernel_checksum() == checksum;
            if (ev.code == KEY_CHAR && ev.text[0] == ' ')
                paused = !paused;
            else if (ev.code == KEY_ENTER)
                next = true;
        }

        if (!paused) {
            uint64_t start = arch_cycles();
            uint32_t before = total;
            while (arch_cycles() - start < hz / 40) {
                random_program(code);
                jail_run(code, JAIL_CODE_SIZE, false, &r);
                record(classify(&r));
            }
            rate = (uint32_t)((total - before) * hz / (arch_cycles() - start));
        }
        uint64_t now = timer_uptime_ms();
        if (!paused && now - checked_at > 1000) {
            intact = intact && kernel_checksum() == checksum;
            checked_at = now;
        }
        /* Göstermek için, en az birkaç komut yaşayan bir program ara. */
        if (next || (!paused && now - shown_at > 1500)) {
            for (int tries = 0; tries < 50; tries++) {
                random_program(code);
                jail_run(code, JAIL_CODE_SIZE, true, &specimen);
                record(classify(&specimen));
                if (specimen.steps >= 5)
                    break;
            }
            shown_at = now;
            next = false;
            memcpy(shown, code, sizeof code);
        }

        ui_clear(BACK);
        draw_stats(rate, intact);
        draw_specimen(shown, &specimen);
        ui_text(20, ui_h - 24, 1, 0x7088B0,
                "Boşluk: durdur / sürdür    Enter: başka bir program göster    Esc: çık");
        ui_present();
        if (paused)
            arch_wait_for_interrupt();
    }
}

static void command_hapishane(const struct command_args *args)
{
    if (args->argc != 1) {
        kprintf("Kullanım: hapishane\n");
        return;
    }
    if (!ui_begin())
        return;
    if (!jail_open()) {
        ui_end();
        kprintf("Hapishane kurulamadı: zamanlayıcı kesmesi yok ya da sayfalama beş basamaklı.\n");
        return;
    }
    total = 0;
    for (int i = 0; i < DEATHS; i++)
        counts[i] = 0;
    for (int i = 0; i < WALL_W * WALL_H; i++)
        wall[i] = 0;
    random_state = arch_cycles() | 1;

    uint64_t checksum = kernel_checksum();
    bool intact = !attack_scene() || random_scene(checksum);
    jail_close();
    ui_end();
    kprintf("%u rastgele program çalıştı, %u tanesini zamanlayıcı durdurdu. Çekirdek %s.\n",
            total, counts[D_LOOP], intact ? "sapasağlam" : "DEĞİŞTİ");
}

SHELL_COMMAND(hapishane, "hapishane", command_hapishane,
              "Rastgele baytları program diye çalıştırır; çekirdek ayakta kalır.");
