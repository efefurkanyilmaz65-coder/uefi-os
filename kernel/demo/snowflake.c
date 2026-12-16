/*
 * snowflake.c — Ekranda dönen 3D kar tanesi (grafik gösterimi).
 *
 * Ekran kartı sürücüsü, OpenGL ya da işletim sistemi yok: her pikseli işlemci
 * hesaplıyor. Çekirdek -mgeneral-regs-only ile derlendiği için float da yok;
 * bütün 3D matematik tam sayılarla (sabit noktalı, Q14) yapılıyor.
 *
 * Bir karenin yolu:
 *   1. Arka plan: RAM'deki tampona dikey renk geçişi.
 *   2. Yağan kar: 3D noktalar aşağı düşer, uzaktakiler küçük ve soluk görünür.
 *   3. Kar tanesi: 6 kollu, dallanan (fraktal) bir çizgi modeli. Her uç nokta
 *      döndürülür (Z, X, Y eksenleri), perspektifle 2D'ye izdüşürülür, çizgiler
 *      Bresenham algoritmasıyla çizilir. Yakındaki çizgiler parlak, uzaktakiler soluk.
 *   4. Yazılar: konsol fontuyla tamponun üstüne.
 *   5. Tampon tek seferde ekrana kopyalanır (çift tampon: titreme olmaz).
 *
 * Zamanlama işlemcinin TSC sayacıyla yapılıyor (arch_cycles); zamanlayıcı
 * kesmesi (E5) gerekmiyor. Tuşlar: oklar döndürür, + / - yakınlaştırır,
 * boşluk dönmeyi durdurur, Esc çıkar.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "arch.h"
#include "demo.h"
#include "fb.h"
#include "fbcon.h"
#include "font.h"
#include "keyboard.h"
#include "kprintf.h"
#include "string.h"
#include "utf8.h"
#include "sin_table.h"

/* ------------------------------------------------------------------ tampon */

#define MAX_W DEMO_MAX_W        /* Tampon en fazla bu kadar; ekran büyükse ortalanır */
#define MAX_H DEMO_MAX_H
#define frame demo_frame        /* Ortak tampon (canvas.c), piyano ile paylaşılır */
static uint32_t view_w, view_h;         /* Kullanılan alan */

#define RGB(r, g, b) (((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b))

/* Pikseli "en parlak olan kazanır" kuralıyla yazar: üst üste binen çizgiler
 * birbirini silmez, kesişimler parlar. */
static inline void plot(int x, int y, uint32_t c)
{
    if ((unsigned)x >= view_w || (unsigned)y >= view_h)
        return;
    uint32_t *p = &frame[(size_t)y * MAX_W + (unsigned)x];
    uint32_t o = *p;
    uint32_t r = (o >> 16 & 0xFF) > (c >> 16 & 0xFF) ? (o & 0xFF0000) : (c & 0xFF0000);
    uint32_t g = (o >> 8 & 0xFF) > (c >> 8 & 0xFF) ? (o & 0x00FF00) : (c & 0x00FF00);
    uint32_t b = (o & 0xFF) > (c & 0xFF) ? (o & 0x0000FF) : (c & 0x0000FF);
    *p = r | g | b;
}

/* Rengi 0-256 arası bir katsayıyla karartır. */
static inline uint32_t scale(uint32_t c, uint32_t k)
{
    return RGB((c >> 16 & 0xFF) * k >> 8, (c >> 8 & 0xFF) * k >> 8, (c & 0xFF) * k >> 8);
}

/* Bresenham çizgi algoritması: yalnızca tam sayı toplama ve karşılaştırma.
 * Her piksele bir de yarı parlak "hale" eklenir; çizgiler ışıldıyormuş gibi görünür. */
static void line(int x0, int y0, int x1, int y1, uint32_t c)
{
    uint32_t halo = scale(c, 90);
    int dx = x1 > x0 ? x1 - x0 : x0 - x1;
    int dy = y1 > y0 ? y0 - y1 : y1 - y0;      /* negatif */
    int sx = x0 < x1 ? 1 : -1;
    int sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;

    for (int guard = 0; guard < 4096; guard++) {
        plot(x0, y0, c);
        plot(x0 + 1, y0, halo);
        plot(x0 - 1, y0, halo);
        plot(x0, y0 + 1, halo);
        plot(x0, y0 - 1, halo);
        if (x0 == x1 && y0 == y1)
            break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

/* ------------------------------------------------------------ trigonometri */

/* Açılar "adım" cinsinden: tam tur SIN_STEPS (1536) adım, 60 derece = 256 adım. */
static inline int32_t isin(int32_t a)
{
    a %= SIN_STEPS;
    if (a < 0)
        a += SIN_STEPS;
    return sin_table[a];
}

static inline int32_t icos(int32_t a)
{
    return isin(a + SIN_STEPS / 4);
}

#define DEG60 (SIN_STEPS / 6)

/* --------------------------------------------------------------- model */

/* Model birimi: kolun uzunluğu 1000. Her çizgi iki 3D uç nokta. */
struct seg {
    int16_t x0, y0, z0, x1, y1, z1;
    uint8_t core;               /* 1: ortadaki altıgen prizma (daha parlak çizilir) */
};

#define MAX_SEGS 600
static struct seg segs[MAX_SEGS];
static int nsegs;

static void add_seg(int x0, int y0, int z0, int x1, int y1, int z1, bool core)
{
    if (nsegs < MAX_SEGS)
        segs[nsegs++] = (struct seg){ (int16_t)x0, (int16_t)y0, (int16_t)z0,
                                      (int16_t)x1, (int16_t)y1, (int16_t)z1, core };
}

/* Merkezden uzaklaştıkça kolun hafifçe öne ya da arkaya eğilmesi. Gerçek kar
 * tanesi düz bir levhadır; bu küçük eğim döndürünce derinliği görünür kılar. */
static int arm_z(int x, int y, int sign)
{
    int r = (x < 0 ? -x : x) + (y < 0 ? -y : y);   /* Yaklaşık uzaklık */
    return sign * r / 7;
}

/* Bir dal: (x, y)'den a yönünde len uzunluğunda. depth > 0 ise üzerinden üç
 * çift alt dal çıkar (±60 derece). Kar kristallerindeki dallanma da 60 derecedir. */
static void branch(int x, int y, int a, int len, int depth, int zs)
{
    int x1 = x + (int)((int64_t)len * icos(a) / SIN_ONE);
    int y1 = y + (int)((int64_t)len * isin(a) / SIN_ONE);
    add_seg(x, y, arm_z(x, y, zs), x1, y1, arm_z(x1, y1, zs), false);
    if (depth == 0)
        return;

    static const int at[3] = { 380, 600, 800 };     /* Dalın neresinden (binde) */
    for (int i = 0; i < 3; i++) {
        int px = x + (x1 - x) * at[i] / 1000;
        int py = y + (y1 - y) * at[i] / 1000;
        int sub = len * (depth == 2 ? 360 : 300) / 1000 * (1000 - at[i] / 2) / 1000;
        branch(px, py, a + DEG60, sub, depth - 1, zs);
        branch(px, py, a - DEG60, sub, depth - 1, zs);
    }
}

static void build_snowflake(void)
{
    nsegs = 0;
    for (int arm = 0; arm < 6; arm++)
        branch(0, 0, arm * DEG60, 1000, 2, (arm & 1) ? 1 : -1);

    /* Ortada altıgen prizma: üst ve alt altıgen + dikey kenarlar. */
    const int r = 210, h = 80;
    for (int i = 0; i < 6; i++) {
        int a0 = i * DEG60 + DEG60 / 2, a1 = a0 + DEG60;
        int x0 = r * icos(a0) / SIN_ONE, y0 = r * isin(a0) / SIN_ONE;
        int x1 = r * icos(a1) / SIN_ONE, y1 = r * isin(a1) / SIN_ONE;
        add_seg(x0, y0, h, x1, y1, h, true);
        add_seg(x0, y0, -h, x1, y1, -h, true);
        add_seg(x0, y0, -h, x0, y0, h, true);
    }
}

/* ------------------------------------------------------------ yağan kar */

#define NFLAKES 260
struct flake { int32_t x, y, z; int32_t phase; };
static struct flake flakes[NFLAKES];
static uint32_t rng = 0x2026u;

static uint32_t rnd(void)               /* Basit doğrusal eşleşik üreteç */
{
    rng = rng * 1103515245u + 12345u;
    return rng >> 8;
}

static void reset_flake(struct flake *f, bool anywhere)
{
    f->x = (int32_t)(rnd() % 5200) - 2600;
    f->z = 400 + (int32_t)(rnd() % 3600);          /* Kameradan uzaklık */
    f->y = anywhere ? (int32_t)(rnd() % 3000) - 1500 : -1500 - (int32_t)(rnd() % 300);
    f->phase = (int32_t)(rnd() % SIN_STEPS);
}

static void draw_flakes(uint32_t dt_ms, uint32_t t_ms)
{
    int cx = (int)view_w / 2, cy = (int)view_h / 2;
    int focal = (int)view_h * 7 / 10;
    for (int i = 0; i < NFLAKES; i++) {
        struct flake *f = &flakes[i];
        /* Yakındakiler hızlı düşer (paralaks): derinlik hissinin kaynağı. */
        f->y += (int32_t)(dt_ms * (260000 / (uint32_t)f->z + 60) / 100);
        if (f->y > 1500)
            reset_flake(f, false);

        int32_t sway = isin(f->phase + (int32_t)(t_ms / 4)) * 60 / SIN_ONE;
        int sx = cx + (f->x + sway) * focal / f->z;
        int sy = cy + f->y * focal / f->z;
        uint32_t k = f->z < 1000 ? 256 : 256 * 1000 / (uint32_t)f->z + 40;
        uint32_t c = scale(RGB(225, 240, 255), k > 256 ? 256 : k);

        plot(sx, sy, c);
        if (f->z < 2200) {                          /* Yakındakiler büyük */
            plot(sx + 1, sy, c); plot(sx, sy + 1, c); plot(sx + 1, sy + 1, c);
        }
        if (f->z < 1100) {
            plot(sx - 1, sy, c); plot(sx, sy - 1, c); plot(sx + 2, sy, c); plot(sx, sy + 2, c);
        }
    }
}

/* --------------------------------------------------------------- yazı */

/* UTF-8 metni konsol fontuyla tampona yazar (zemin şeffaf, gölgeli). */
static void text(int x, int y, const char *s, uint32_t color)
{
    struct utf8_decoder d = { 0 };
    uint32_t w = font_width(), h = font_height(), bpr = font_bytes_per_row();

    for (; *s; s++) {
        uint32_t cps[2];
        int n = utf8_feed(&d, (uint8_t)*s, cps);
        for (int k = 0; k < n; k++) {
            const uint8_t *g = font_glyph_bitmap(font_glyph_index(cps[k]));
            for (uint32_t row = 0; row < h; row++)
                for (uint32_t col = 0; col < w; col++)
                    if (g[row * bpr + (col >> 3)] & (0x80 >> (col & 7))) {
                        plot(x + (int)col + 1, y + (int)row + 1, RGB(0, 0, 0));
                        plot(x + (int)col, y + (int)row, color);
                    }
            x += (int)w;
        }
    }
}

/* ------------------------------------------------------------ ana döngü */

void snowflake_demo(void)
{
    view_w = fb_width() < MAX_W ? fb_width() : MAX_W;
    view_h = fb_height() < MAX_H ? fb_height() : MAX_H;
    if (view_w == 0 || view_h == 0)
        return;
    uint32_t off_x = (fb_width() - view_w) / 2, off_y = (fb_height() - view_h) / 2;

    build_snowflake();
    for (int i = 0; i < NFLAKES; i++)
        reset_flake(&flakes[i], true);
    keyboard_init();

    uint64_t hz = arch_cycles_per_second();
    uint64_t hz_ms = hz / 1000 ? hz / 1000 : 1;
    kprintf("3D kar tanesi: %u segment, TSC %llu MHz. Esc ile çıkılır.\n",
            nsegs, (unsigned long long)(hz / 1000000));

    /* Satır başına arka plan rengi: yukarıda gece mavisi, aşağıda biraz açık. */
    static uint32_t sky[MAX_H];
    for (uint32_t y = 0; y < view_h; y++) {
        uint32_t k = y * 256 / view_h;
        sky[y] = RGB(5 + 12 * k / 256, 10 + 30 * k / 256, 30 + 55 * k / 256);
    }

    int32_t spin = 0, tumble = 0;       /* Açılar, adım * 256 (kesirli birikim için) */
    int32_t user_x = 0, user_y = 0;     /* Ok tuşlarıyla eklenen eğim */
    int32_t zoom = 1000;                /* Binde */
    bool paused = false;
    uint64_t start = arch_cycles(), prev = start, fps_t = start;
    uint32_t frames = 0, fps = 0;
    char line1[96], line2[96];

    for (;;) {
        /* --- tuşlar --- */
        keyboard_poll();
        struct key_event ev;
        while (keyboard_read_event(&ev)) {
            switch (ev.code) {
            case KEY_ESC:   goto done;
            case KEY_LEFT:  user_y -= SIN_STEPS / 48; break;
            case KEY_RIGHT: user_y += SIN_STEPS / 48; break;
            case KEY_UP:    user_x -= SIN_STEPS / 48; break;
            case KEY_DOWN:  user_x += SIN_STEPS / 48; break;
            case KEY_CHAR:
                if (ev.text[0] == '+' && zoom < 1800) zoom += 100;
                if (ev.text[0] == '-' && zoom > 400)  zoom -= 100;
                if (ev.text[0] == ' ') paused = !paused;
                break;
            default: break;
            }
        }

        /* --- zaman --- */
        uint64_t now = arch_cycles();
        uint32_t dt_ms = (uint32_t)((now - prev) / hz_ms);
        if (dt_ms > 100)
            dt_ms = 100;                /* Takılma sonrası sıçramasın */
        prev = now;
        uint32_t t_ms = (uint32_t)((now - start) / hz_ms);
        if (!paused) {
            spin   += (int32_t)(dt_ms * SIN_STEPS * 256 / 14000);   /* 14 sn'de bir tur */
            tumble += (int32_t)(dt_ms * SIN_STEPS * 256 / 9000);
        }

        /* --- arka plan ve yağan kar --- */
        for (uint32_t y = 0; y < view_h; y++) {
            uint32_t *row = &frame[(size_t)y * MAX_W];
            for (uint32_t x = 0; x < view_w; x++)
                row[x] = sky[y];
        }
        draw_flakes(dt_ms, t_ms);

        /* --- kar tanesi: döndür, izdüşür, çiz --- */
        int32_t az = spin >> 8;
        int32_t ay = (tumble >> 8) + user_y;
        int32_t ax = SIN_STEPS / 10 + isin(tumble >> 9) * (SIN_STEPS / 12) / SIN_ONE + user_x;
        int32_t sz = isin(az), cz = icos(az), sx = isin(ax), cx = icos(ax), sy = isin(ay), cy = icos(ay);

        const int32_t dist = 2600;                              /* Kameranın uzaklığı */
        int32_t focal = (int32_t)view_h * 46 / 100 * dist / 1000 * zoom / 1000;
        int scx = (int)view_w / 2, scy = (int)view_h / 2;

        for (int i = 0; i < nsegs; i++) {
            const struct seg *s = &segs[i];
            int px[2], py[2];
            int32_t depth = 0;
            for (int e = 0; e < 2; e++) {
                int32_t x = e ? s->x1 : s->x0, y = e ? s->y1 : s->y0, z = e ? s->z1 : s->z0;
                int32_t x1 = (x * cz - y * sz) >> 14, y1 = (x * sz + y * cz) >> 14;     /* Z ekseni */
                int32_t y2 = (y1 * cx - z * sx) >> 14, z2 = (y1 * sx + z * cx) >> 14;   /* X ekseni */
                int32_t x3 = (x1 * cy + z2 * sy) >> 14, z3 = (z2 * cy - x1 * sy) >> 14; /* Y ekseni */
                px[e] = scx + (int)(x3 * focal / (z3 + dist));      /* Perspektif: uzak = küçük */
                py[e] = scy + (int)(y2 * focal / (z3 + dist));
                depth += z3;
            }
            /* Derinliğe göre parlaklık: -1100 (yakın) → 256, +1100 (uzak) → 90 */
            int32_t k = 173 - depth / 2 * 83 / 1100;
            k = k < 90 ? 90 : (k > 256 ? 256 : k);
            uint32_t c = s->core ? RGB(190, 240, 255) : RGB(140, 205, 255);
            line(px[0], py[0], px[1], py[1], scale(c, (uint32_t)k));
        }

        /* --- yazılar --- */
        frames++;
        if (now - fps_t >= hz) {
            fps = frames;
            frames = 0;
            fps_t = now;
        }
        ksnprintf(line1, sizeof line1, "UEFI OS · 3D kar tanesi · %u FPS · %u çizgi", fps, nsegs);
        ksnprintf(line2, sizeof line2, "GPU yok, float yok: her piksel işlemcide, tam sayı matematiğiyle");
        text(16, 14, line1, RGB(235, 245, 255));
        text(16, 14 + (int)font_height() + 4, line2, RGB(140, 180, 220));
        text(16, (int)view_h - (int)font_height() - 12,
             "Oklar: döndür   + / -: yakınlaş   Boşluk: durdur   Esc: çık", RGB(140, 180, 220));

        fb_present(off_x, off_y, view_w, view_h, frame, MAX_W);

        /* Çok hızlı makinede saniyede ~60 kareden fazla çizme. */
        while (arch_cycles() - now < hz / 60)
            arch_wait_for_interrupt();
    }

done:
    fbcon_redraw();
    kprintf("3D kar tanesi kapatıldı.\n");
}
