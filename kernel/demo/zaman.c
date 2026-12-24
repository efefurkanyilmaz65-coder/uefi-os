/*
 * zaman.c — "zaman" komutu: çekirdeği kaydet, geçmişteki bir ana dön.
 *
 *   zaman kaydet : şu anı RAM'e kopyala
 *   zaman geri   : son kayda dön
 *   zaman        : bütün kayıtları bir koridorda gösterir, istenene gidilir
 *
 * Koridordaki resimler kayıt anındaki gerçek ekranlardır. Derinlik hesabı 16.16 sabit
 * noktalı sayılarla yapılır (65536 = 1,0), çekirdekte kayan nokta yok.
 */
#include "arch.h"
#include "console.h"
#include "demo.h"
#include "fb.h"
#include "fbcon.h"
#include "keyboard.h"
#include "kprintf.h"
#include "shell.h"
#include "snapshot.h"
#include "string.h"
#include "timer.h"
#include "ui.h"

#define ONE    65536
#define IMG_W  SNAPSHOT_IMG_W
#define IMG_H  SNAPSHOT_IMG_H
#define STARS  160
#define SPACE  0x04060E

static size_t changed[SNAPSHOT_MAX];
static uint64_t ms_cycles;                  /* 1 ms kaç TSC adımı */

/* Resmi (cx, cy) ortalı, w genişliğinde çizer; fog: 0 net, 256 uzay renginde. */
static void draw_image(const uint32_t *img, int cx, int cy, int w, int fog, uint32_t border)
{
    int h = w * IMG_H / IMG_W, x0 = cx - w / 2, y0 = cy - h / 2;
    uint32_t step = (uint32_t)(IMG_W * ONE / w);
    int first = x0 < 0 ? 0 : x0, last = x0 + w < ui_w ? x0 + w : ui_w;

    ui_frame(x0 - 2, y0 - 2, w + 4, h + 4, 2, ui_mix(border, SPACE, fog));
    int keep = 256 - fog;
    for (int y = y0 < 0 ? 0 : y0; y < y0 + h && y < ui_h; y++) {
        const uint32_t *src = &img[((uint32_t)(y - y0) * step >> 16) * IMG_W];
        uint32_t *dst = &demo_frame[y * DEMO_MAX_W];
        uint32_t u = (uint32_t)(first - x0) * step;
        for (int x = first; x < last; x++, u += step) {
            uint32_t c = src[u >> 16];
            /* Kırmızı+mavi ve yeşili ayrı çarpmak, üç kanalı iki çarpmada karartır. */
            dst[x] = ((c & 0xFF00FF) * (uint32_t)keep >> 8 & 0xFF00FF) |
                     ((c & 0x00FF00) * (uint32_t)keep >> 8 & 0x00FF00);
        }
    }
}

/* Kameranın yanından akan yıldızlar: hareketin yönünü gösterir. */
static void draw_stars(int camera)
{
    uint32_t seed = 12345;
    for (int i = 0; i < STARS; i++) {
        seed = seed * 1103515245 + 12345;
        int sx = (int)(seed >> 16 & 0x7FF) - 1024;
        seed = seed * 1103515245 + 12345;
        int sy = (int)(seed >> 16 & 0x3FF) - 512;
        int z = (int)(((uint32_t)(i * ONE / 16) + (uint32_t)camera) % (10 * ONE)) + ONE / 4;
        int x = ui_w / 2 + (int)((int64_t)sx * ONE / z), y = ui_h / 2 + (int)((int64_t)sy * ONE / z);
        int size = z < 2 * ONE ? 3 : z < 4 * ONE ? 2 : 1;
        if (x >= 0 && y >= 0)
            ui_rect(x, y, size, size, ui_mix(0xA0C8FF, SPACE, z / (10 * ONE / 220)));
    }
}

/* Kayıt i'nin resmi; i == snapshot_count() "şimdi" demektir. */
static const uint32_t *image_of(int i)
{
    return i == snapshot_count() ? snapshot_now_image() : snapshot_get(i)->image;
}

/*
 * Koridoru çizer. camera: hangi katmanın önündeyiz (16.16, 0 = en eski kayıt).
 * zoom: 0 = uzaktan bakış, 65536 = öndeki katman ekranı tam kaplıyor.
 */
static void draw_corridor(int camera, int zoom)
{
    ui_clear(SPACE);
    draw_stars(-camera * 2 - zoom * 3);
    /* Uzaktakiler (eski kayıtlar) önce, yakındakiler sonra. */
    for (int i = 0; i <= snapshot_count(); i++) {
        int z = camera - i * ONE;               /* Kameradan geçmişe doğru uzaklık */
        if (z < -ONE / 2)
            continue;                           /* Arkamızda kaldı */
        int scale = (int)((int64_t)ONE * ONE / (ONE + (int64_t)z * 2 / 5));
        int w = (int)((int64_t)IMG_W * scale >> 16);
        w += (int)((int64_t)(ui_w - w) * zoom >> 16);
        /* Geçmiş yukarı doğru uzaklaşır. */
        int y = ui_h / 2 + 50 - (int)((int64_t)(ONE - scale) * 520 >> 16);
        y += (int)((int64_t)(ui_h / 2 - y) * zoom >> 16);
        int fog = z > 0 ? z / (ONE / 34) : -z / (ONE / 500);
        if (fog > 230)
            fog = 230;
        bool selected = z > -ONE / 2 && z < ONE / 2;
        draw_image(image_of(i), ui_w / 2, y, w, fog, selected ? 0x55FFFF : 0x4A6FA5);
    }
}

static void draw_caption(int selected)
{
    ui_text_center(18, 2, 0xFFFFFF, "ZAMAN KORİDORU");
    ui_text_center(ui_h - 26, 1, 0x7088B0,
                   "Yukarı: geçmişe   Aşağı: bugüne   Enter: o ana dön   Esc: vazgeç");
    char line[160];
    if (selected == snapshot_count()) {
        ksnprintf(line, sizeof line, "ŞİMDİ   çekirdeğin saati %llu.%02llu s",
                  (unsigned long long)(timer_uptime_ms() / 1000),
                  (unsigned long long)(timer_uptime_ms() % 1000 / 10));
        ui_text_center(ui_h - 92, 2, 0xFFFF55, line);
        return;
    }
    const struct snapshot *s = snapshot_get(selected);
    uint64_t ago = (arch_cycles() - s->cycles) / ms_cycles;
    ksnprintf(line, sizeof line, "Kayıt %u   %llu.%llu saniye önce", s->number,
              (unsigned long long)(ago / 1000), (unsigned long long)(ago % 1000 / 100));
    ui_text_center(ui_h - 92, 2, 0x55FFFF, line);
    ksnprintf(line, sizeof line,
              "saat %02u:%02u:%02u   kopya RAM'de 0x%llx adresinde, %llu KiB   o andan beri %llu bayt değişti",
              s->wall.hour, s->wall.minute, s->wall.second,
              (unsigned long long)(uintptr_t)s->copy,
              (unsigned long long)(snapshot_size() / 1024), (unsigned long long)changed[selected]);
    ui_text_center(ui_h - 54, 1, 0xB0C4DE, line);
}

/* Kamerayı ve yakınlaşmayı ms sürede hedefe götürür (yumuşak kalkış ve duruş). */
static void fly(int cam0, int cam1, int zoom0, int zoom1, uint32_t ms)
{
    uint64_t start = arch_cycles();
    for (;;) {
        uint64_t t = (arch_cycles() - start) * ONE / (ms * ms_cycles);
        if (t > ONE)
            t = ONE;
        int64_t ease = (int64_t)(t * t / ONE * (3 * ONE - 2 * t) / ONE);   /* 3t² - 2t³ */
        draw_corridor(cam0 + (int)((cam1 - cam0) * ease >> 16),
                      zoom0 + (int)((zoom1 - zoom0) * ease >> 16));
        ui_present();
        if (t == ONE)
            return;
        arch_wait_for_interrupt();
    }
}

/* Açılış: ekran geri çekilip koridordaki yerini alır. */
static bool open_corridor(void)
{
    fbcon_thumbnail(snapshot_now_image(), IMG_W, IMG_H);
    ms_cycles = arch_cycles_per_second() / 1000;
    if (!ui_begin())
        return false;
    int now = snapshot_count() * ONE;
    fly(now, now, ONE, 0, 700);
    return true;
}

/* Seçilen kayda uçar ve belleği geri yükler. */
static _Noreturn void travel(int from, int target)
{
    int distance = from > target ? from - target : target - from;
    fly(from * ONE, target * ONE, 0, 0, 500 + 250 * (uint32_t)distance);
    fly(target * ONE, target * ONE, 0, ONE, 500);
    snapshot_restore(target);
}

static void browse(void)
{
    for (int i = 0; i < snapshot_count(); i++)
        changed[i] = snapshot_changed_bytes(i);
    if (!open_corridor())
        return;
    int selected = snapshot_count();
    for (;;) {
        draw_corridor(selected * ONE, 0);
        draw_caption(selected);
        ui_present();

        keyboard_poll();
        struct key_event ev;
        while (keyboard_read_event(&ev)) {
            int next = selected;
            if (ev.code == KEY_UP && selected > 0)
                next--;
            else if (ev.code == KEY_DOWN && selected < snapshot_count())
                next++;
            else if (ev.code == KEY_ESC || (ev.code == KEY_ENTER && selected == snapshot_count())) {
                fly(selected * ONE, snapshot_count() * ONE, 0, ONE, 500);
                ui_end();
                return;
            } else if (ev.code == KEY_ENTER)
                travel(selected, selected);
            if (next != selected) {
                fly(selected * ONE, next * ONE, 0, 0, 350);
                selected = next;
            }
        }
        arch_wait_for_interrupt();
    }
}

static void print_ms(uint64_t ms)
{
    kprintf("%llu.%02llu", (unsigned long long)(ms / 1000), (unsigned long long)(ms % 1000 / 10));
}

static void save(const struct boot_info *bi)
{
    enum snapshot_result result = snapshot_save(bi);

    if (result == SNAPSHOT_FAILED) {
        kprintf("16-64 MiB arasında kayda yetecek boş bellek yok.\n");
    } else if (result == SNAPSHOT_SAVED) {
        const struct snapshot *s = snapshot_get(snapshot_count() - 1);
        uint64_t us = s->copy_cycles / (arch_cycles_per_second() / 1000000);
        kprintf("Kayıt %u alındı: %llu KiB, %llu.%llu ms.\n", s->number,
                (unsigned long long)(snapshot_size() / 1024),
                (unsigned long long)(us / 1000), (unsigned long long)(us % 1000 / 100));
    } else {
        /* Bellek kayıt anına döndü. Yalnızca bölgenin dışındaki yolculuk notu ve
         * donanımın sayacı (TSC) gelecekten haberdar. */
        const struct snapshot_trip *trip = snapshot_last_trip();
        uint64_t real = (trip->cycles - trip->saved_cycles) / (arch_cycles_per_second() / 1000);
        uint8_t old;
        while (keyboard_pop_scancode(&old)) { }     /* Kayıt anında bekleyen tuşlar eskidi */
        ui_end();
        kprintf(ANSI_BOLD ANSI_CYAN "Geçmişe dönüldü: kayıt %u." ANSI_RESET " Çekirdeğin saati ",
                trip->number);
        print_ms(trip->uptime_ms);
        kprintf(" → ");
        print_ms(timer_uptime_ms());
        kprintf(" s.\nDonanım geri dönmez: işlemcinin sayacına göre arada ");
        print_ms(real);
        kprintf(" s geçti (%u. yolculuk).\n", trip->trips);
    }
}

static void command_zaman(const struct command_args *args)
{
    const char *what = args->argc == 2 ? args->argv[1] : "";
    if (strcmp(what, "kaydet") == 0) {
        save(args->bi);
    } else if (args->argc == 1 || strcmp(what, "geri") == 0) {
        if (snapshot_count() == 0) {
            kprintf("Henüz kayıt yok. Önce: zaman kaydet\n");
        } else if (args->argc == 1) {
            browse();
        } else {
            if (!open_corridor())
                snapshot_restore(snapshot_count() - 1);     /* Küçük ekran: gösterimsiz dön */
            travel(snapshot_count(), snapshot_count() - 1);
        }
    } else {
        kprintf("Kullanım: zaman [kaydet|geri]\n");
    }
}

SHELL_COMMAND(zaman, "zaman", command_zaman,
              "zaman [kaydet|geri]: bilgisayarı kaydedilen ana döndürür.");
