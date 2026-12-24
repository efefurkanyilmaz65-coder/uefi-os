/*
 * bughunt.c — "Böcek Avı": devre kartı üstünde geçen küçük bir arena oyunu.
 *
 * Oyuncu çekirdeği koruyan bir bekçidir. Kartın dört kenarındaki G/Ç
 * portlarından içeri "bug"lar (böcekler) girer; bekçi WASD ile yürür, ok
 * tuşlarıyla sekiz yöne ateş eder. Her dalga bir süre boyunca böcek gelir,
 * süre bitip arena temizlenince bir sonraki dalgaya (yeni kart düzenine)
 * geçilir. Üç dalga bitince oyun kazanılır.
 *
 * Gösterim açısından oyun, çekirdeğin dört parçasını aynı anda kullanır:
 *   - Ekran: her kare RAM'deki ortak tampona (demo_frame) çizilip tek seferde
 *     ekrana kopyalanır (çift tampon). Arena 16x16 karo, karo 16 piksel;
 *     her mantıksal piksel ekranda 3x3 olarak çizilir.
 *   - Klavye: yürürken ateş etmek için AYNI ANDA birden çok tuşun basılı olup
 *     olmadığını bilmek gerekir. Bu yüzden çözülmüş tuş olayları değil, ham
 *     basma/bırakma kodları (scancode set 1, e0 önekiyle) okunur.
 *   - Zaman: oyun mantığı TSC sayacıyla saniyede 60 adım ilerler (sabit adım).
 *     Zamanlayıcı kesmesi (E5) gerekmez.
 *   - Ses: atış, vuruş ve can kaybı PC hoparlöründen (PIT kanal 2) çalar.
 *     Ses beklemeden başlatılır, süresi dolunca ana döngü susturur.
 *
 * Bellek ayırıcı yok: bütün nesneler sabit boyutlu statik dizilerde. Kesirli
 * hız için konumlar 1/16 piksel birimindedir (sabit nokta); float kullanılmaz.
 *
 * Tuşlar: WASD yürü · oklar ateş · P duraklat · M sesi aç/kapat ·
 *         Enter başla · R yeniden başla · Esc çık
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

/* ------------------------------------------------------------ boyutlar */

#define MAX_W   DEMO_MAX_W
#define MAX_H   DEMO_MAX_H
#define frame   demo_frame          /* Ortak tampon (canvas.c) */

#define TILE    16                  /* Karo boyu, mantıksal piksel */
#define MAP_N   16                  /* Arena 16x16 karo */
#define ARENA   (TILE * MAP_N)      /* 256 mantıksal piksel */
#define PX      3                   /* Bir mantıksal piksel = 3x3 ekran pikseli */
#define FP      16                  /* Konumlar 1/16 piksel */

#define FPS          60
#define WAVES        3
#ifndef WAVE_SECONDS
#define WAVE_SECONDS 45             /* Test için derlerken değiştirilebilir */
#endif
#define LIVES        3

#define MAX_BULLETS   48
#define MAX_ENEMIES   48
#define MAX_ITEMS     8
#define MAX_PARTICLES 160

#define RGB(r, g, b) (((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b))

static uint32_t view_w, view_h;     /* Kullanılan tampon alanı */
static int ax0, ay0;                /* Arenanın tampondaki sol üst köşesi (ekran pikseli) */

/* ------------------------------------------------------- rastgele sayı */

static uint32_t rng_state = 0x2545F491;

static uint32_t rnd(void)           /* xorshift32 */
{
    uint32_t x = rng_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return rng_state = x;
}

static int rnd_range(int n)         /* 0 .. n-1 */
{
    return n > 0 ? (int)(rnd() % (uint32_t)n) : 0;
}

/* ------------------------------------------------------------- haritalar */

/* '#' kenar, '.' zemin, 'C' bellek çipi (engel), 'G' G/Ç portu (böcek girişi).
 * Portlar her kenarın ortasında; bekçi portlardan çıkamaz. */
static const char *const maps[WAVES][MAP_N] = {
    {
        "#######GG#######",
        "#..............#",
        "#..............#",
        "#..CC......CC..#",
        "#..C........C..#",
        "#..............#",
        "#..............#",
        "G..............G",
        "G..............G",
        "#..............#",
        "#..............#",
        "#..C........C..#",
        "#..CC......CC..#",
        "#..............#",
        "#..............#",
        "#######GG#######",
    },
    {
        "#######GG#######",
        "#..............#",
        "#..............#",
        "#...C......C...#",
        "#...C......C...#",
        "#..............#",
        "#.....CCCC.....#",
        "G..............G",
        "G..............G",
        "#.....CCCC.....#",
        "#..............#",
        "#...C......C...#",
        "#...C......C...#",
        "#..............#",
        "#..............#",
        "#######GG#######",
    },
    {
        "#######GG#######",
        "#..............#",
        "#.CC...CC...CC.#",
        "#..............#",
        "#..C........C..#",
        "#..C..C..C..C..#",
        "#..............#",
        "G...C......C...G",
        "G...C......C...G",
        "#..............#",
        "#..C..C..C..C..#",
        "#..C........C..#",
        "#..............#",
        "#.CC...CC...CC.#",
        "#..............#",
        "#######GG#######",
    },
};

static int cur_map;

static char tile_at(int tx, int ty)
{
    if (tx < 0 || ty < 0 || tx >= MAP_N || ty >= MAP_N)
        return '#';
    return maps[cur_map][ty][tx];
}

/* (x, y) merkezli, yarı boyutu hw x hh olan kutu katı bir karoya değiyor mu?
 * Konumlar sabit noktalı (1/16 piksel). Bekçi için portlar da duvardır. */
static bool blocked(int32_t x, int32_t y, int hw, int hh, bool is_player)
{
    int x0 = (int)(x / FP) - hw, x1 = (int)(x / FP) + hw - 1;
    int y0 = (int)(y / FP) - hh, y1 = (int)(y / FP) + hh - 1;
    for (int ty = y0 / TILE; ty <= y1 / TILE; ty++)
        for (int tx = x0 / TILE; tx <= x1 / TILE; tx++) {
            char t = tile_at(tx, ty);
            if (t == '#' || t == 'C' || (t == 'G' && is_player))
                return true;
        }
    return x0 < 0 || y0 < 0 || x1 >= ARENA || y1 >= ARENA;
}

/* -------------------------------------------------------------- nesneler */

enum enemy_kind { BUG, FAST, BIG };

struct enemy_info {
    int speed;          /* 1/16 piksel / adım */
    int hp;
    int half;           /* Çarpışma kutusunun yarı boyu */
    int score;
};

static const struct enemy_info enemy_info[] = {
    [BUG]  = { 9,  1, 6, 10 },
    [FAST] = { 15, 1, 5, 20 },
    [BIG]  = { 6,  3, 8, 30 },
};

struct bullet   { bool on; int32_t x, y, dx, dy; };
struct enemy    { bool on; uint8_t kind; int8_t hp; int32_t x, y; int wander_dx, wander_dy, wander_t, flash; };
struct item     { bool on; bool power; int32_t x, y; int life; };
struct particle { bool on; int32_t x, y, dx, dy; int life; uint32_t color; };

static struct bullet   bullets[MAX_BULLETS];
static struct enemy    enemies[MAX_ENEMIES];
static struct item     items[MAX_ITEMS];
static struct particle parts[MAX_PARTICLES];

enum game_state { ST_TITLE, ST_PLAY, ST_DYING, ST_WAVE_CLEAR, ST_OVER, ST_WIN };

static struct {
    enum game_state state;
    int state_t;                /* Durumda geçen adım sayısı */
    int wave;                   /* 0..WAVES-1 */
    int wave_left;              /* Dalgada kalan adım */
    int lives;
    uint32_t score, best;
    int32_t px, py;             /* Bekçinin konumu (1/16 piksel) */
    int face_dx, face_dy;       /* Son bakış yönü (çizim için) */
    int fire_cd;                /* Atış bekleme süresi */
    int power_t;                /* Hızlı atış güçlendirmesinin kalan süresi */
    int spawn_t;                /* Sonraki böceğe kadar adım */
    int invuln;                 /* Yeniden doğunca kısa dokunulmazlık */
    bool paused, muted;
    uint32_t kills, shots;
    uint32_t ticks;             /* Toplam adım (animasyon) */
} g;

/* ------------------------------------------------------------- klavye */

/* Scancode set 1: basılı tutulan tuşların tablosu. Ok tuşları e0 önekli
 * geldiği için ayrı tutulur. */
enum {
    SC_ESC = 0x01, SC_W = 0x11, SC_A = 0x1E, SC_S = 0x1F, SC_D = 0x20,
    SC_P = 0x19, SC_M = 0x32, SC_R = 0x13, SC_ENTER = 0x1C, SC_SPACE = 0x39,
    SCX_UP = 0x48, SCX_DOWN = 0x50, SCX_LEFT = 0x4B, SCX_RIGHT = 0x4D,
};

static bool key[128], key_ext[128];

/* Bekleyen tuş kodlarını okur. Esc'ye basıldıysa false döner.
 * "Bir kez basma" tuşları (P, M, R, Enter) olay olarak işlenir. */
static bool read_keys(bool *press_enter, bool *press_r)
{
    static bool extended;
    uint8_t sc;

    keyboard_poll();
    while (keyboard_pop_scancode(&sc)) {
        if (sc == 0xE0) {
            extended = true;
            continue;
        }
        bool release = sc & 0x80;
        uint8_t code = sc & 0x7F;
        if (extended) {
            extended = false;
            key_ext[code] = !release;
            continue;
        }
        bool was_down = key[code];
        key[code] = !release;
        if (release || was_down)        /* Tuş tekrarı (basılı tutma) yeni olay değildir */
            continue;
        switch (code) {
        case SC_ESC:   return false;
        case SC_P:     if (g.state == ST_PLAY) g.paused = !g.paused; break;
        case SC_M:     g.muted = !g.muted; if (g.muted) arch_speaker_off(); break;
        case SC_R:     *press_r = true; break;
        case SC_ENTER:
        case SC_SPACE: *press_enter = true; break;
        default:       break;
        }
    }
    return true;
}

/* ---------------------------------------------------------------- ses */

/* Basit ses kuyruğu: en fazla 4 notalık kısa efekt. Notalar beklemeden
 * başlatılır; ana döngü her adımda süresi dolanı bir sonrakine geçirir. */
static struct { uint32_t centi_hz[4]; int frames[4]; int n, i, left; } sfx;

static void sfx_play(int n, const uint32_t *hz, const int *frames)
{
    if (g.muted)
        return;
    sfx.n = n;
    sfx.i = 0;
    for (int k = 0; k < n; k++) {
        sfx.centi_hz[k] = hz[k];
        sfx.frames[k] = frames[k];
    }
    sfx.left = sfx.frames[0];
    arch_speaker_tone(sfx.centi_hz[0]);
}

static void sfx_step(void)
{
    if (sfx.n == 0)
        return;
    if (--sfx.left > 0)
        return;
    if (++sfx.i >= sfx.n || g.muted) {
        sfx.n = 0;
        arch_speaker_off();
        return;
    }
    sfx.left = sfx.frames[sfx.i];
    arch_speaker_tone(sfx.centi_hz[sfx.i]);
}

static void sfx_shot(void)  { static const uint32_t h[] = { 180000, 120000 }; static const int f[] = { 1, 1 }; sfx_play(2, h, f); }
static void sfx_hit(void)   { static const uint32_t h[] = { 60000, 90000 };   static const int f[] = { 2, 2 }; sfx_play(2, h, f); }
static void sfx_item(void)  { static const uint32_t h[] = { 104650, 131851, 156798 }; static const int f[] = { 3, 3, 5 }; sfx_play(3, h, f); }
static void sfx_die(void)   { static const uint32_t h[] = { 39200, 32963, 26163, 19600 }; static const int f[] = { 8, 8, 8, 16 }; sfx_play(4, h, f); }
static void sfx_wave(void)  { static const uint32_t h[] = { 52325, 65925, 78399, 104650 }; static const int f[] = { 6, 6, 6, 14 }; sfx_play(4, h, f); }

/* ----------------------------------------------------------- çizim */

/* Mantıksal pikseli (arena koordinatı) 3x3 blok olarak çizer. */
static inline void lp(int x, int y, uint32_t c)
{
    if ((unsigned)x >= ARENA || (unsigned)y >= ARENA)
        return;
    uint32_t *p = &frame[(size_t)(ay0 + y * PX) * MAX_W + (unsigned)(ax0 + x * PX)];
    for (int r = 0; r < PX; r++, p += MAX_W)
        p[0] = p[1] = p[2] = c;
}

/* Ekran koordinatında dolu dikdörtgen */
static void rect(int x, int y, int w, int h, uint32_t c)
{
    for (int j = y < 0 ? 0 : y; j < y + h && j < (int)view_h; j++)
        for (int i = x < 0 ? 0 : x; i < x + w && i < (int)view_w; i++)
            frame[(size_t)j * MAX_W + (unsigned)i] = c;
}

/* UTF-8 metni konsol fontuyla, 'sc' katı büyüklükte ve gölgeli yazar. */
static int text(int x, int y, const char *s, uint32_t color, int sc)
{
    struct utf8_decoder d = { 0 };
    uint32_t w = font_width(), h = font_height(), bpr = font_bytes_per_row();
    for (; *s; s++) {
        uint32_t cps[2];
        int n = utf8_feed(&d, (uint8_t)*s, cps);
        for (int k = 0; k < n; k++) {
            const uint8_t *gl = font_glyph_bitmap(font_glyph_index(cps[k]));
            for (uint32_t row = 0; row < h; row++)
                for (uint32_t col = 0; col < w; col++)
                    if (gl[row * bpr + (col >> 3)] & (0x80 >> (col & 7))) {
                        rect(x + (int)col * sc + sc, y + (int)row * sc + sc, sc, sc, RGB(0, 0, 0));
                        rect(x + (int)col * sc, y + (int)row * sc, sc, sc, color);
                    }
            x += (int)w * sc;
        }
    }
    return x;
}

static int text_width(const char *s, int sc)
{
    int n = 0;
    for (; *s; s++)
        if (((uint8_t)*s & 0xC0) != 0x80)
            n++;
    return n * (int)font_width() * sc;
}

static void text_center(int cx, int y, const char *s, uint32_t color, int sc)
{
    text(cx - text_width(s, sc) / 2, y, s, color, sc);
}

/* Küçük resimler (sprite): her karakter bir renk, '.' saydam. */
static uint32_t pal(char ch)
{
    switch (ch) {
    case 'k': return RGB(12, 14, 20);       /* kontur */
    case 'b': return RGB(40, 100, 220);     /* bekçi mavisi */
    case 'B': return RGB(110, 170, 255);    /* açık mavi */
    case 'v': return RGB(120, 240, 255);    /* vizör */
    case 'g': return RGB(170, 180, 195);    /* gri */
    case 'r': return RGB(215, 45, 55);      /* böcek kırmızısı */
    case 'R': return RGB(255, 130, 110);    /* açık kırmızı */
    case 'p': return RGB(140, 60, 200);     /* büyük böcek moru */
    case 'P': return RGB(210, 140, 255);
    case 'y': return RGB(190, 225, 30);     /* glitch */
    case 'Y': return RGB(245, 255, 150);
    case 'w': return RGB(255, 255, 255);
    case 'o': return RGB(240, 170, 20);     /* altın */
    case 'O': return RGB(255, 230, 120);
    default:  return 0;
    }
}

/* Bekçi (16x16): kask, vizör, omuzlar; iki adımlık yürüme karesi */
static const char *const guard_a[16] = {
    "....kkkkkkkk....",
    "...kBBBBBBBBk...",
    "..kBBbbbbbbBBk..",
    "..kBbbbbbbbbBk..",
    "..kbkkkkkkkkbk..",
    "..kbkvvvvvvkbk..",
    "..kbkvwvvwvkbk..",
    "..kbkkkkkkkkbk..",
    "...kbbbbbbbbk...",
    ".kkkbBBBBBBbkkk.",
    "kggkbbbbbbbbkggk",
    "kggkbbBBBBbbkggk",
    ".kkkbbbbbbbbkkk.",
    "...kbbkkkkbbk...",
    "...kbbk..kbbk...",
    "...kkkk..kkkk...",
};
static const char *const guard_b[16] = {
    "....kkkkkkkk....",
    "...kBBBBBBBBk...",
    "..kBBbbbbbbBBk..",
    "..kBbbbbbbbbBk..",
    "..kbkkkkkkkkbk..",
    "..kbkvvvvvvkbk..",
    "..kbkvwvvwvkbk..",
    "..kbkkkkkkkkbk..",
    "...kbbbbbbbbk...",
    ".kkkbBBBBBBbkkk.",
    "kggkbbbbbbbbkggk",
    "kggkbbBBBBbbkggk",
    ".kkkbbbbbbbbkkk.",
    "...kbbkkkkbbk...",
    "...kbbk...kkk...",
    "...kkkk.........",
};

/* Böcek (14x14): anten, iki parçalı gövde, altı bacak */
static const char *const bug_a[14] = {
    "...k......k...",
    "....k....k....",
    "....kkkkkk....",
    "...krwrrwrk...",
    "k..kkkkkkkk..k",
    ".kkrRRrrRRrkk.",
    "..krrrrrrrrk..",
    "kkkrrRrrRrrkkk",
    "..krrrrrrrrk..",
    "kkkrrrrrrrrkkk",
    "..krrRrrRrrk..",
    "...krrrrrrk...",
    "k...kkkkkk...k",
    "..............",
};
static const char *const bug_b[14] = {
    "....k....k....",
    "...k......k...",
    "....kkkkkk....",
    "...krwrrwrk...",
    ".k.kkkkkkkk.k.",
    "k.krRRrrRRrk.k",
    ".kkrrrrrrrrkk.",
    "..krrRrrRrrk..",
    ".kkrrrrrrrrkk.",
    "..krrrrrrrrk..",
    "kkkrrRrrRrrkkk",
    "...krrrrrrk...",
    ".k..kkkkkk..k.",
    "..............",
};
/* Glitch (12x12): küçük, sarı-yeşil, gözleri parlak */
static const char *const fast_a[12] = {
    "..k......k..",
    "...k....k...",
    "..kkyyyykk..",
    ".kyyYYYYyyk.",
    "kkyYwyywYykk",
    ".kyyyyyyyyk.",
    "kkyykkkkyykk",
    ".kyyyyyyyyk.",
    "..kyyyyyyk..",
    ".k.kkkkkk.k.",
    "k..........k",
    "............",
};
static const char *const fast_b[12] = {
    "...k....k...",
    "..k......k..",
    "..kkyyyykk..",
    "kkyyYYYYyykk",
    ".kyYwyywYyk.",
    "kkyyyyyyyykk",
    ".kyykkkkyyk.",
    "kkyyyyyyyykk",
    "..kyyyyyyk..",
    "k..kkkkkk..k",
    ".k........k.",
    "............",
};
/* Büyük böcek (18x18): mor, iri gözlü */
static const char *const big_a[18] = {
    "....k........k....",
    ".....k......k.....",
    "......kkkkkk......",
    ".....kppppppk.....",
    "....kpPwppwPpk....",
    "k..kkkkkkkkkkkk..k",
    ".kkpPPppppppPPpkk.",
    "...kppppppppppk...",
    "kkkpppPppppPpppkkk",
    "...kppppppppppk...",
    "kkkppPPppppPPppkkk",
    "...kppppppppppk...",
    "kkkppppppppppppkkk",
    "...kppPppppPppk...",
    "....kppppppppk....",
    "k....kkkkkkkk....k",
    "..................",
    "..................",
};
static const char *const big_b[18] = {
    ".....k......k.....",
    "....k........k....",
    "......kkkkkk......",
    ".....kppppppk.....",
    "....kpPwppwPpk....",
    ".k.kkkkkkkkkkkk.k.",
    "k.kpPPppppppPPpk.k",
    ".kkppppppppppppkk.",
    "...kppPppppPppk...",
    ".kkppppppppppppkk.",
    "...kpPPppppPPpk...",
    "kkkppppppppppppkkk",
    "...kppppppppppk...",
    ".kkppPppppPppppkk.",
    "....kppppppppk....",
    ".k...kkkkkkkk...k.",
    "..................",
    "..................",
};
static const char *const coin_s[9] = {
    "...kkk...",
    ".kkOOOkk.",
    ".kOOooOk.",
    "kOOoOooOk",
    "kOooOooOk",
    "kOooOoook",
    ".kOooook.",
    ".kkooookk",
    "...kkk...",
};
/* Yama (güçlendirme): mavi kutu, beyaz artı */
static const char *const power_s[10] = {
    "kkkkkkkkkk",
    "kBBBBBBBBk",
    "kBbbwwbbBk",
    "kBbbwwbbBk",
    "kBwwwwwwBk",
    "kBwwwwwwBk",
    "kBbbwwbbBk",
    "kBbbwwbbBk",
    "kBBBBBBBBk",
    "kkkkkkkkkk",
};

#define SHADOW RGB(8, 36, 22)

/* Sprite'ı arenaya çizer. Önce bir piksel sağa ve iki piksel aşağı kaymış
 * gölgesi çizilir; karakterler zeminden ayrılsın diye. flash: beyaz çiz. */
static void sprite(const char *const *rows, int n, int cx, int cy, bool flash)
{
    int w = (int)strlen(rows[0]);
    int x0 = cx - w / 2, y0 = cy - n / 2;
    for (int r = 0; r < n; r++)
        for (int c = 0; c < w; c++)
            if (rows[r][c] != '.')
                lp(x0 + c + 1, y0 + r + 2, SHADOW);
    for (int r = 0; r < n; r++)
        for (int c = 0; c < w; c++) {
            char ch = rows[r][c];
            if (ch != '.')
                lp(x0 + c, y0 + r, flash && ch != 'k' ? RGB(255, 255, 255) : pal(ch));
        }
}

/* Sprite'ı yan panellere, ekran koordinatında ve 'sc' katı büyüklükte çizer.
 * dim: soluk gri (ör. kaybedilmiş can) */
static void sprite_screen(const char *const *rows, int n, int x, int y, int sc, bool dim)
{
    int w = (int)strlen(rows[0]);
    for (int r = 0; r < n; r++)
        for (int c = 0; c < w; c++) {
            char ch = rows[r][c];
            if (ch == '.')
                continue;
            uint32_t col = pal(ch);
            if (dim)
                col = ch == 'k' ? RGB(20, 24, 32) : RGB(58, 66, 80);
            rect(x + c * sc, y + r * sc, sc, sc, col);
        }
}

/* Zemin: sakin, koyu yeşil devre kartı. Karolar dama tahtası gibi iki çok
 * yakın tonda; bazı karolarda soluk bir yol (trace) var. Desen karo
 * koordinatından türetilir, her karede aynı kalır. */
static uint32_t tile_hash(int tx, int ty)
{
    uint32_t h = (uint32_t)(tx * 73856093) ^ (uint32_t)(ty * 19349663) ^ (uint32_t)(cur_map * 83492791);
    h ^= h >> 13;
    h *= 0x5bd1e995;
    return h ^ (h >> 15);
}

static void draw_floor_tile(int tx, int ty)
{
    uint32_t base = ((tx + ty) & 1) ? RGB(22, 74, 46) : RGB(25, 80, 50);
    const uint32_t trace = RGB(32, 95, 60);
    uint32_t h = tile_hash(tx, ty);
    int x0 = tx * TILE, y0 = ty * TILE;
    for (int y = 0; y < TILE; y++)
        for (int x = 0; x < TILE; x++)
            lp(x0 + x, y0 + y, base);
    if ((h & 3) == 0)
        for (int x = 0; x < TILE; x++) lp(x0 + x, y0 + 7, trace);
    else if ((h & 3) == 1)
        for (int y = 0; y < TILE; y++) lp(x0 + 7, y0 + y, trace);
}

static bool is_wall(int tx, int ty)
{
    char t = tile_at(tx, ty);
    return t == '#';
}

/* Kenar: düz koyu çerçeve; yalnızca arenaya bakan kenarda açık bir çizgi */
static void draw_wall_tile(int tx, int ty)
{
    int x0 = tx * TILE, y0 = ty * TILE;
    bool open_d = ty + 1 < MAP_N && !is_wall(tx, ty + 1) && tile_at(tx, ty + 1) != 'G';
    bool open_u = ty > 0 && !is_wall(tx, ty - 1) && tile_at(tx, ty - 1) != 'G';
    bool open_r = tx + 1 < MAP_N && !is_wall(tx + 1, ty) && tile_at(tx + 1, ty) != 'G';
    bool open_l = tx > 0 && !is_wall(tx - 1, ty) && tile_at(tx - 1, ty) != 'G';
    for (int y = 0; y < TILE; y++)
        for (int x = 0; x < TILE; x++) {
            uint32_t c = RGB(46, 56, 72);
            if ((open_d && y >= TILE - 2) || (open_u && y < 2) ||
                (open_r && x >= TILE - 2) || (open_l && x < 2))
                c = RGB(92, 108, 132);
            lp(x0 + x, y0 + y, c);
        }
}

/* Bellek çipi (engel): siyah gövde, iki yanda gümüş bacaklar */
static void draw_chip_tile(int tx, int ty)
{
    draw_floor_tile(tx, ty);
    int x0 = tx * TILE, y0 = ty * TILE;
    for (int y = 1; y < TILE - 1; y++)
        for (int x = 3; x < TILE - 3; x++)
            lp(x0 + x, y0 + y, (y == 1 || x == 3) ? RGB(64, 64, 72) : RGB(26, 26, 30));
    for (int y = 3; y < TILE - 2; y += 3) {
        lp(x0 + 1, y0 + y, RGB(200, 200, 210)); lp(x0 + 2, y0 + y, RGB(200, 200, 210));
        lp(x0 + 13, y0 + y, RGB(200, 200, 210)); lp(x0 + 14, y0 + y, RGB(200, 200, 210));
    }
    lp(x0 + 5, y0 + 3, RGB(220, 220, 220));
}

/* G/Ç portu: koyu açıklık, turuncu çerçeve ve içeri bakan ok. Böcekler
 * buradan girer. Ok, portun hangi kenarda olduğuna göre döner. */
static void draw_gate_tile(int tx, int ty)
{
    int x0 = tx * TILE, y0 = ty * TILE;
    bool horiz = ty == 0 || ty == MAP_N - 1;            /* Üst/alt kenar */
    int dir = (ty == 0 || tx == 0) ? 1 : -1;            /* İçeri doğru */
    for (int y = 0; y < TILE; y++)
        for (int x = 0; x < TILE; x++) {
            int across = horiz ? x : y;                 /* Port boyunca */
            bool frame_px = horiz ? (tile_at(tx - 1, ty) != 'G' && across < 2) || (tile_at(tx + 1, ty) != 'G' && across > TILE - 3)
                                  : (tile_at(tx, ty - 1) != 'G' && across < 2) || (tile_at(tx, ty + 1) != 'G' && across > TILE - 3);
            lp(x0 + x, y0 + y, frame_px ? RGB(235, 150, 30) : RGB(10, 12, 18));
        }
    /* Ok (chevron): ucu arenaya bakan, iki piksel kalın bir "V" */
    int mid = TILE / 2, tip = dir > 0 ? 12 : 3;
    for (int i = 0; i < 5; i++)
        for (int t = 0; t < 2; t++) {
            int along = tip - dir * (i + t);
            int a1 = mid - 1 - i, a2 = mid + i;
            if (horiz) { lp(x0 + a1, y0 + along, RGB(235, 150, 30)); lp(x0 + a2, y0 + along, RGB(235, 150, 30)); }
            else       { lp(x0 + along, y0 + a1, RGB(235, 150, 30)); lp(x0 + along, y0 + a2, RGB(235, 150, 30)); }
        }
}

static void draw_arena(void)
{
    for (int ty = 0; ty < MAP_N; ty++)
        for (int tx = 0; tx < MAP_N; tx++)
            switch (tile_at(tx, ty)) {
            case '#': draw_wall_tile(tx, ty); break;
            case 'C': draw_chip_tile(tx, ty); break;
            case 'G': draw_gate_tile(tx, ty); break;
            default:  draw_floor_tile(tx, ty); break;
            }
}

/* ------------------------------------------------------------ parçacık */

static void burst(int32_t x, int32_t y, uint32_t color, int n)
{
    for (int i = 0; i < MAX_PARTICLES && n > 0; i++) {
        if (parts[i].on)
            continue;
        parts[i] = (struct particle){ true, x, y, rnd_range(49) - 24, rnd_range(49) - 24,
                                      14 + rnd_range(14), color };
        n--;
    }
}

/* ---------------------------------------------------------- oyun mantığı */

static void clear_objects(void)
{
    memset(bullets, 0, sizeof bullets);
    memset(enemies, 0, sizeof enemies);
    memset(items, 0, sizeof items);
}

static void place_player(void)
{
    g.px = (ARENA / 2) * FP;
    g.py = (ARENA / 2) * FP;
    /* Ortada çip varsa en yakın boş yeri bul */
    for (int r = 0; r < 8 && blocked(g.px, g.py, 6, 7, true); r++)
        g.py += TILE * FP;
    g.face_dx = 0;
    g.face_dy = 1;
    g.invuln = FPS * 2;
}

static void start_wave(int w)
{
    g.wave = w;
    cur_map = w;
    g.wave_left = WAVE_SECONDS * FPS;
    g.spawn_t = FPS;
    clear_objects();
    place_player();
    g.state = ST_PLAY;
    g.state_t = 0;
}

static void new_game(void)
{
    g.lives = LIVES;
    g.score = 0;
    g.kills = g.shots = 0;
    g.power_t = 0;
    g.paused = false;
    memset(parts, 0, sizeof parts);
    start_wave(0);
}

static void spawn_enemy(void)
{
    int slot = -1;
    for (int i = 0; i < MAX_ENEMIES; i++)
        if (!enemies[i].on) { slot = i; break; }
    if (slot < 0)
        return;

    /* Dört porttan birini seç: üst, alt, sol, sağ (her biri 2 karo geniş) */
    int side = rnd_range(4), off = 7 + rnd_range(2);
    int tx = side == 2 ? 0 : side == 3 ? MAP_N - 1 : off;
    int ty = side == 0 ? 0 : side == 1 ? MAP_N - 1 : off;

    int roll = rnd_range(100), kind = BUG;
    if (g.wave >= 1 && roll < 25 + g.wave * 5) kind = FAST;
    if (g.wave >= 1 && roll >= 88 - g.wave * 4) kind = BIG;

    struct enemy *e = &enemies[slot];
    memset(e, 0, sizeof *e);
    e->on = true;
    e->kind = (uint8_t)kind;
    e->hp = (int8_t)enemy_info[kind].hp;
    e->x = (tx * TILE + TILE / 2) * FP;
    e->y = (ty * TILE + TILE / 2) * FP;
}

/* Hız vektörünü (dx, dy: -1, 0, 1) uzunluğu 'speed' olacak şekilde ölçekler.
 * Çapraz için 181/256 ≈ 1/√2. */
static void dir_scale(int dx, int dy, int speed, int32_t *vx, int32_t *vy)
{
    int s = (dx && dy) ? speed * 181 / 256 : speed;
    *vx = dx * s;
    *vy = dy * s;
}

static void move_box(int32_t *x, int32_t *y, int32_t vx, int32_t vy, int hw, int hh,
                     bool is_player, bool *hit_x, bool *hit_y)
{
    *hit_x = *hit_y = false;
    if (vx && !blocked(*x + vx, *y, hw, hh, is_player)) *x += vx; else if (vx) *hit_x = true;
    if (vy && !blocked(*x, *y + vy, hw, hh, is_player)) *y += vy; else if (vy) *hit_y = true;
}

static bool overlap(int32_t ax, int32_t ay, int ah, int32_t bx, int32_t by, int bh)
{
    int32_t d = (ah + bh) * FP;
    return ax - bx < d && bx - ax < d && ay - by < d && by - ay < d;
}

static void kill_enemy(struct enemy *e)
{
    const struct enemy_info *in = &enemy_info[e->kind];
    static const uint32_t colors[] = { RGB(255, 90, 70), RGB(230, 255, 90), RGB(200, 120, 255) };
    burst(e->x, e->y, colors[e->kind], 10 + in->half);
    g.score += (uint32_t)in->score;
    g.kills++;
    e->on = false;

    int roll = rnd_range(100);
    if (roll < 14) {
        for (int i = 0; i < MAX_ITEMS; i++)
            if (!items[i].on) {
                items[i] = (struct item){ true, roll < 4, e->x, e->y, 8 * FPS };
                break;
            }
    }
    sfx_hit();
}

static void lose_life(void)
{
    g.lives--;
    burst(g.px, g.py, RGB(120, 200, 255), 40);
    sfx_die();
    g.state = ST_DYING;
    g.state_t = 0;
}

static void update_play(void)
{
    g.ticks++;

    /* --- yürüme --- */
    int mx = (key[SC_D] ? 1 : 0) - (key[SC_A] ? 1 : 0);
    int my = (key[SC_S] ? 1 : 0) - (key[SC_W] ? 1 : 0);
    if (mx || my) {
        int32_t vx, vy;
        bool hx, hy;
        dir_scale(mx, my, 20, &vx, &vy);
        move_box(&g.px, &g.py, vx, vy, 6, 7, true, &hx, &hy);
        g.face_dx = mx;
        g.face_dy = my;
    }

    /* --- ateş --- */
    int fx = (key_ext[SCX_RIGHT] ? 1 : 0) - (key_ext[SCX_LEFT] ? 1 : 0);
    int fy = (key_ext[SCX_DOWN] ? 1 : 0) - (key_ext[SCX_UP] ? 1 : 0);
    if (g.fire_cd > 0)
        g.fire_cd--;
    if ((fx || fy) && g.fire_cd == 0) {
        for (int i = 0; i < MAX_BULLETS; i++)
            if (!bullets[i].on) {
                struct bullet *b = &bullets[i];
                b->on = true;
                b->x = g.px;
                b->y = g.py;
                dir_scale(fx, fy, 56, &b->dx, &b->dy);
                break;
            }
        g.fire_cd = g.power_t > 0 ? 5 : 12;
        g.face_dx = fx;
        g.face_dy = fy;
        g.shots++;
        if (sfx.n == 0)
            sfx_shot();
    }
    if (g.power_t > 0)
        g.power_t--;
    if (g.invuln > 0)
        g.invuln--;

    /* --- mermiler --- */
    for (int i = 0; i < MAX_BULLETS; i++) {
        struct bullet *b = &bullets[i];
        if (!b->on)
            continue;
        b->x += b->dx;
        b->y += b->dy;
        int bx = (int)(b->x / FP), by = (int)(b->y / FP);
        char t = tile_at(bx / TILE, by / TILE);
        if (bx < 0 || by < 0 || bx >= ARENA || by >= ARENA || t == '#' || t == 'C') {
            if (t == 'C' || t == '#')
                burst(b->x - b->dx, b->y - b->dy, RGB(255, 230, 120), 3);
            b->on = false;
            continue;
        }
        for (int k = 0; k < MAX_ENEMIES; k++) {
            struct enemy *e = &enemies[k];
            if (e->on && overlap(b->x, b->y, 1, e->x, e->y, enemy_info[e->kind].half)) {
                b->on = false;
                e->flash = 4;
                if (--e->hp <= 0)
                    kill_enemy(e);
                break;
            }
        }
    }

    /* --- yeni böcekler --- */
    if (g.wave_left > 0) {
        g.wave_left--;
        if (--g.spawn_t <= 0) {
            spawn_enemy();
            /* Dalga ilerledikçe ve süre azaldıkça daha sık gelirler */
            int base = 70 - g.wave * 15;
            int t = base - (WAVE_SECONDS * FPS - g.wave_left) / (FPS * 3);
            g.spawn_t = (t < 16 ? 16 : t) + rnd_range(20);
        }
    }

    /* --- böcekler --- */
    int alive = 0;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        struct enemy *e = &enemies[i];
        if (!e->on)
            continue;
        alive++;
        const struct enemy_info *in = &enemy_info[e->kind];
        if (e->flash > 0)
            e->flash--;

        int dx, dy;
        if (e->wander_t > 0) {          /* Engelden kurtulmak için kısa sapma */
            e->wander_t--;
            dx = e->wander_dx;
            dy = e->wander_dy;
        } else {
            int32_t ddx = g.px - e->x, ddy = g.py - e->y;
            dx = ddx > 2 * FP ? 1 : ddx < -2 * FP ? -1 : 0;
            dy = ddy > 2 * FP ? 1 : ddy < -2 * FP ? -1 : 0;
            if (e->kind == FAST && rnd_range(8) == 0) {   /* "glitch": ara sıra zıplar */
                dx = rnd_range(3) - 1;
                dy = rnd_range(3) - 1;
            }
        }
        int32_t vx, vy;
        bool hx, hy;
        dir_scale(dx, dy, in->speed, &vx, &vy);
        move_box(&e->x, &e->y, vx, vy, in->half, in->half, false, &hx, &hy);
        if ((hx && (!dy || hy)) || (hy && (!dx || hx))) {
            /* İki yönde de takıldı: dik bir yöne bir süre yürü */
            e->wander_t = 20 + rnd_range(25);
            if (hx) { e->wander_dx = 0; e->wander_dy = rnd_range(2) ? 1 : -1; }
            else    { e->wander_dy = 0; e->wander_dx = rnd_range(2) ? 1 : -1; }
        }

        /* Birbirlerinin içine girmesinler: üst üste binenleri hafifçe it */
        for (int k = i + 1; k < MAX_ENEMIES; k++) {
            struct enemy *o = &enemies[k];
            if (!o->on || !overlap(e->x, e->y, in->half - 1, o->x, o->y, enemy_info[o->kind].half - 1))
                continue;
            int32_t px = e->x < o->x ? -FP : FP, py = e->y < o->y ? -FP : FP;
            if (!blocked(e->x + px, e->y + py, in->half, in->half, false)) { e->x += px; e->y += py; }
        }

        if (g.invuln == 0 && overlap(e->x, e->y, in->half - 1, g.px, g.py, 5)) {
            lose_life();
            return;
        }
    }

    /* --- toplanan şeyler --- */
    for (int i = 0; i < MAX_ITEMS; i++) {
        struct item *it = &items[i];
        if (!it->on)
            continue;
        if (--it->life <= 0) {
            it->on = false;
            continue;
        }
        if (overlap(it->x, it->y, 5, g.px, g.py, 6)) {
            it->on = false;
            if (it->power)
                g.power_t = 10 * FPS;
            else
                g.score += 50;
            sfx_item();
        }
    }

    /* --- dalga bitti mi? --- */
    if (g.wave_left == 0 && alive == 0) {
        g.state = ST_WAVE_CLEAR;
        g.state_t = 0;
        g.score += 100u * (uint32_t)(g.wave + 1);
        sfx_wave();
    }
}

static void update_particles(void)
{
    for (int i = 0; i < MAX_PARTICLES; i++) {
        struct particle *p = &parts[i];
        if (!p->on)
            continue;
        p->x += p->dx;
        p->y += p->dy;
        p->dx = p->dx * 7 / 8;
        p->dy = p->dy * 7 / 8;
        if (--p->life <= 0)
            p->on = false;
    }
}

static void update(bool press_enter, bool press_r)
{
    g.state_t++;
    switch (g.state) {
    case ST_TITLE:
        g.ticks++;
        if (press_enter)
            new_game();
        break;
    case ST_PLAY:
        if (!g.paused)
            update_play();
        break;
    case ST_DYING:
        g.ticks++;
        if (g.state_t >= FPS * 3 / 2) {
            if (g.lives <= 0) {
                g.state = ST_OVER;
                g.state_t = 0;
                if (g.score > g.best) g.best = g.score;
            } else {
                memset(enemies, 0, sizeof enemies);
                memset(bullets, 0, sizeof bullets);
                place_player();
                g.state = ST_PLAY;
                g.state_t = 0;
            }
        }
        break;
    case ST_WAVE_CLEAR:
        g.ticks++;
        if (g.state_t >= FPS * 2) {
            if (g.wave + 1 >= WAVES) {
                g.state = ST_WIN;
                g.state_t = 0;
                if (g.score > g.best) g.best = g.score;
            } else {
                start_wave(g.wave + 1);
            }
        }
        break;
    case ST_OVER:
    case ST_WIN:
        g.ticks++;
        if (press_r || press_enter)
            new_game();
        break;
    }
    if (!g.paused)
        update_particles();
    sfx_step();
}

/* --------------------------------------------------------- ekran çizimi */

static void draw_objects(void)
{
    /* Toplanacaklar: son 2 saniyede yanıp söner */
    for (int i = 0; i < MAX_ITEMS; i++) {
        struct item *it = &items[i];
        if (!it->on || (it->life < 2 * FPS && (it->life / 6) % 2))
            continue;
        if (it->power) sprite(power_s, 10, (int)(it->x / FP), (int)(it->y / FP), false);
        else           sprite(coin_s, 9, (int)(it->x / FP), (int)(it->y / FP), false);
    }

    /* Böcekler: vurulunca bir an beyaz parlar */
    bool alt = (g.ticks / 8) & 1;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        struct enemy *e = &enemies[i];
        if (!e->on)
            continue;
        int x = (int)(e->x / FP), y = (int)(e->y / FP);
        switch (e->kind) {
        case BUG:  sprite(alt ? bug_a : bug_b, 14, x, y, e->flash); break;
        case FAST: sprite(alt ? fast_a : fast_b, 12, x, y, e->flash); break;
        default:   sprite(alt ? big_a : big_b, 18, x, y, e->flash); break;
        }
    }

    /* Bekçi: dokunulmazken yanıp söner, ölürken görünmez */
    if (g.state == ST_PLAY || g.state == ST_WAVE_CLEAR) {
        if (!(g.invuln > 0 && (g.invuln / 4) % 2)) {
            bool moving = key[SC_W] || key[SC_A] || key[SC_S] || key[SC_D];
            sprite(moving && ((g.ticks / 7) & 1) ? guard_b : guard_a, 16,
                   (int)(g.px / FP), (int)(g.py / FP), false);
        }
    }

    /* Mermiler: camgöbeği enerji topu; beyaz çekirdek, açık hale */
    for (int i = 0; i < MAX_BULLETS; i++) {
        struct bullet *b = &bullets[i];
        if (!b->on)
            continue;
        int x = (int)(b->x / FP), y = (int)(b->y / FP);
        for (int dy = -2; dy <= 2; dy++)
            for (int dx = -2; dx <= 2; dx++) {
                int d = (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
                if (d <= 1)      lp(x + dx, y + dy, RGB(255, 255, 255));
                else if (d <= 2) lp(x + dx, y + dy, RGB(70, 225, 255));
                else if (d == 3) lp(x + dx, y + dy, RGB(30, 130, 160));
            }
    }

    /* Parçacıklar */
    for (int i = 0; i < MAX_PARTICLES; i++)
        if (parts[i].on)
            lp((int)(parts[i].x / FP), (int)(parts[i].y / FP), parts[i].color);
}

/* Klavye tuşu görseli: açık gri kapak, koyu kenar, ortada etiket.
 * arrow: 0 yok, 1 yukarı, 2 aşağı, 3 sol, 4 sağ (fontta ok glifi olmayabilir,
 * bu yüzden üçgen çizilir). */
static void keycap(int x, int y, int w, const char *label, int arrow, bool lit)
{
    rect(x, y + 4, w, 36, RGB(70, 76, 90));                         /* alt gölge */
    rect(x, y, w, 36, lit ? RGB(255, 210, 80) : RGB(205, 212, 225));
    rect(x + 3, y + 3, w - 6, 26, lit ? RGB(255, 228, 140) : RGB(232, 236, 244));
    uint32_t ink = RGB(30, 36, 48);
    if (label)
        text(x + (w - text_width(label, 2)) / 2 + 1, y + 1, label, ink, 2);
    int cx = x + w / 2, cy = y + 16;
    for (int i = 0; i < 7; i++)                                     /* üçgen ok */
        switch (arrow) {
        case 1: rect(cx - i, cy - 6 + i * 2, 2 * i + 1, 2, ink); break;
        case 2: rect(cx - i, cy + 6 - i * 2, 2 * i + 1, 2, ink); break;
        case 3: rect(cx - 6 + i * 2, cy - i, 2, 2 * i + 1, ink); break;
        case 4: rect(cx + 6 - i * 2, cy - i, 2, 2 * i + 1, ink); break;
        default: break;
        }
}

static void draw_left_panel(void)
{
    char buf[48];
    int x = 24;
    const uint32_t head = RGB(255, 200, 60), label = RGB(140, 165, 195), val = RGB(245, 248, 255);

    text(x, 24, "BÖCEK AVI", head, 3);
    rect(x, 84, 208, 2, RGB(50, 64, 84));

    text(x, 100, "DALGA", label, 2);
    ksnprintf(buf, sizeof buf, "%d / %d", g.wave + 1, WAVES);
    text(x, 128, buf, val, 3);

    text(x, 196, "KALAN SÜRE", label, 2);
    int secs = (g.wave_left + FPS - 1) / FPS;
    int full = WAVE_SECONDS * FPS;
    uint32_t tc = g.wave_left > full / 3 ? RGB(110, 230, 140) : g.wave_left > full / 8 ? RGB(250, 200, 60) : RGB(255, 100, 90);
    if (g.state == ST_PLAY && g.wave_left == 0) {
        text(x, 224, "Süre doldu:", RGB(250, 200, 60), 2);
        text(x, 252, "kalanları vur!", RGB(250, 200, 60), 2);
    } else {
        ksnprintf(buf, sizeof buf, "%d:%02d", secs / 60, secs % 60);
        text(x, 224, buf, tc, 3);
    }

    text(x, 300, "SKOR", label, 2);
    ksnprintf(buf, sizeof buf, "%u", g.score);
    text(x, 328, buf, val, 3);
    ksnprintf(buf, sizeof buf, "En iyi: %u", g.best);
    text(x, 380, buf, label, 2);

    text(x, 432, "CAN", label, 2);
    for (int i = 0; i < LIVES; i++)
        sprite_screen(guard_a, 16, x + i * 60, 462, 3, i >= g.lives);

    if (g.power_t > 0) {
        text(x, 540, "HIZLI ATEŞ", RGB(120, 220, 255), 2);
        rect(x, 572, 200, 12, RGB(30, 44, 62));
        rect(x, 572, 200 * g.power_t / (10 * FPS), 12, RGB(120, 220, 255));
    }

    ksnprintf(buf, sizeof buf, "Vurulan: %u", g.kills);
    text(x, 740, buf, label, 2);
}

static void draw_right_panel(uint32_t fps)
{
    char buf[48];
    int x = ax0 + ARENA * PX + 24;
    const uint32_t head = RGB(255, 200, 60), val = RGB(245, 248, 255), dim = RGB(140, 165, 195);

    /* Tuşlar: basılı olanlar sarı yanar */
    text(x, 24, "YÜRÜ", head, 2);
    keycap(x + 48, 56, 40, "W", 0, key[SC_W]);
    keycap(x + 4,  100, 40, "A", 0, key[SC_A]);
    keycap(x + 48, 100, 40, "S", 0, key[SC_S]);
    keycap(x + 92, 100, 40, "D", 0, key[SC_D]);

    text(x, 160, "ATEŞ ET", head, 2);
    keycap(x + 48, 192, 40, NULL, 1, key_ext[SCX_UP]);
    keycap(x + 4,  236, 40, NULL, 3, key_ext[SCX_LEFT]);
    keycap(x + 48, 236, 40, NULL, 2, key_ext[SCX_DOWN]);
    keycap(x + 92, 236, 40, NULL, 4, key_ext[SCX_RIGHT]);

    text(x, 296, "P   duraklat", val, 2);
    text(x, 324, g.muted ? "M   ses: kapalı" : "M   ses: açık", val, 2);
    text(x, 352, "Esc çıkış", val, 2);

    text(x, 404, "DÜŞMANLAR", head, 2);
    sprite_screen(bug_a, 14, x + 3, 438, 3, false);
    text(x + 64, 438, "10 puan", val, 2);
    sprite_screen(fast_a, 12, x + 6, 494, 3, false);
    text(x + 64, 490, "20 puan", val, 2);
    text(x + 64, 524, "hızlı", dim, 1);
    sprite_screen(big_a, 18, x, 540, 3, false);
    text(x + 64, 546, "30 puan", val, 2);
    text(x + 64, 580, "3 vuruşta ölür", dim, 1);

    text(x, 612, "TOPLA", head, 2);
    sprite_screen(coin_s, 9, x + 10, 646, 4, false);
    text(x + 64, 652, "+50 puan", val, 2);
    sprite_screen(power_s, 10, x + 8, 694, 4, false);
    text(x + 64, 702, "hızlı ateş", val, 2);

    ksnprintf(buf, sizeof buf, "%u FPS · çift tampon", fps);
    text(x, 760, buf, dim, 1);
}

/* Kalan süre çubuğu: arenanın hemen üstünde */
static void draw_timer_bar(void)
{
    int x = ax0, w = ARENA * PX, y = 8;
    rect(x, y, w, 12, RGB(20, 26, 36));
    int full = WAVE_SECONDS * FPS;
    int fill = g.state == ST_PLAY || g.state == ST_DYING ? w * g.wave_left / full : 0;
    uint32_t c = g.wave_left > full / 3 ? RGB(80, 200, 120) : g.wave_left > full / 8 ? RGB(240, 190, 50) : RGB(230, 70, 60);
    rect(x, y, fill, 12, c);
}

/* Arenanın üstüne koyu perde (yazılar okunur olsun diye) */
static void dim_arena(void)
{
    for (int y = 0; y < ARENA * PX; y++) {
        uint32_t *p = &frame[(size_t)(ay0 + y) * MAX_W + (unsigned)ax0];
        for (int x = 0; x < ARENA * PX; x++)
            p[x] = (p[x] >> 2) & 0x3F3F3F;
    }
}

/* Arenanın ortasında koyu, çerçeveli bir kutu */
static void panel(int cx, int cy, int w, int h, uint32_t border)
{
    int x = cx - w / 2, y = cy - h / 2;
    rect(x - 3, y - 3, w + 6, h + 6, border);
    rect(x, y, w, h, RGB(10, 14, 22));
}

static void draw_overlay(void)
{
    int cx = ax0 + ARENA * PX / 2, cy = ay0 + ARENA * PX / 2;
    char buf[64];
    switch (g.state) {
    case ST_TITLE:
        dim_arena();
        text_center(cx, cy - 250, "BÖCEK AVI", RGB(255, 200, 60), 6);
        text_center(cx, cy - 140, "G/Ç portlarından giren bug'ları vur,", RGB(225, 232, 245), 2);
        text_center(cx, cy - 110, "onlara yakalanma. 3 dalga dayan.", RGB(225, 232, 245), 2);
        sprite_screen(guard_a, 16, cx - 200, cy - 50, 5, false);
        sprite_screen(bug_a, 14, cx - 60, cy - 40, 5, false);
        sprite_screen(fast_a, 12, cx + 40, cy - 30, 5, false);
        sprite_screen(big_a, 18, cx + 120, cy - 55, 5, false);
        text_center(cx, cy + 80, "WASD: yürü     Oklar: ateş et", RGB(150, 200, 255), 2);
        if ((g.ticks / 30) & 1)
            text_center(cx, cy + 160, "Başlamak için Enter", RGB(255, 255, 255), 3);
        break;
    case ST_WAVE_CLEAR:
        panel(cx, cy, 520, 130, RGB(90, 220, 140));
        ksnprintf(buf, sizeof buf, "Dalga %d temizlendi!", g.wave + 1);
        text_center(cx, cy - 48, buf, RGB(120, 255, 160), 3);
        ksnprintf(buf, sizeof buf, "+%u puan", 100u * (unsigned)(g.wave + 1));
        text_center(cx, cy + 12, buf, RGB(255, 230, 120), 2);
        break;
    case ST_DYING:
        panel(cx, cy, 460, 90, RGB(230, 90, 80));
        text_center(cx, cy - 24, g.lives > 0 ? "Bekçi yakalandı!" : "Son can gitti...", RGB(255, 130, 120), 3);
        break;
    case ST_OVER:
        dim_arena();
        panel(cx, cy - 20, 640, 280, RGB(230, 90, 80));
        text_center(cx, cy - 130, "OYUN BİTTİ", RGB(255, 100, 90), 5);
        ksnprintf(buf, sizeof buf, "Skor: %u    Dalga: %d", g.score, g.wave + 1);
        text_center(cx, cy - 20, buf, RGB(240, 245, 255), 2);
        text_center(cx, cy + 60, "R: yeniden dene    Esc: konsola dön", RGB(150, 200, 255), 2);
        break;
    case ST_WIN:
        dim_arena();
        panel(cx, cy - 20, 680, 280, RGB(90, 220, 140));
        text_center(cx, cy - 130, "ÇEKİRDEK GÜVENDE!", RGB(120, 255, 160), 4);
        ksnprintf(buf, sizeof buf, "Skor: %u    Vurulan böcek: %u", g.score, g.kills);
        text_center(cx, cy - 20, buf, RGB(240, 245, 255), 2);
        text_center(cx, cy + 60, "R: yeniden oyna    Esc: konsola dön", RGB(150, 200, 255), 2);
        break;
    case ST_PLAY:
        if (g.paused) {
            dim_arena();
            panel(cx, cy, 520, 180, RGB(150, 200, 255));
            text_center(cx, cy - 50, "DURAKLATILDI", RGB(255, 255, 255), 4);
            text_center(cx, cy + 30, "Devam etmek için P", RGB(150, 200, 255), 2);
        } else if (g.wave_left == 0) {
            text_center(cx, ay0 + 12, "Süre doldu: kalan böcekleri vur!", RGB(255, 230, 120), 2);
        }
        break;
    }
}

static void draw(uint32_t fps)
{
    /* Arka plan: koyu lacivert, aşağı doğru biraz açılır */
    for (uint32_t y = 0; y < view_h; y++) {
        uint32_t c = RGB(8, 12 + y * 10 / view_h, 22 + y * 18 / view_h);
        uint32_t *p = &frame[(size_t)y * MAX_W];
        for (uint32_t x = 0; x < view_w; x++)
            p[x] = c;
    }
    rect(ax0 - 6, ay0 - 6, ARENA * PX + 12, ARENA * PX + 12, RGB(4, 6, 10));
    draw_arena();
    draw_objects();
    draw_timer_bar();
    draw_overlay();
    draw_left_panel();
    draw_right_panel(fps);
}

/* ------------------------------------------------------------ ana döngü */

void bughunt_demo(void)
{
    view_w = fb_width() < MAX_W ? fb_width() : MAX_W;
    view_h = fb_height() < MAX_H ? fb_height() : MAX_H;
    if (view_w < (uint32_t)(ARENA * PX) || view_h < (uint32_t)(ARENA * PX + 28)) {
        kprintf("Böcek Avı en az %ux%u piksel ekran ister.\n", ARENA * PX, ARENA * PX + 28);
        return;
    }
    uint32_t off_x = (fb_width() - view_w) / 2, off_y = (fb_height() - view_h) / 2;
    ax0 = ((int)view_w - ARENA * PX) / 2;
    ay0 = (int)view_h - ARENA * PX - 4;

    keyboard_init();
    memset(key, 0, sizeof key);
    memset(key_ext, 0, sizeof key_ext);
    memset(&sfx, 0, sizeof sfx);

    uint32_t best = g.best;             /* En iyi skor demo kapanıp açılınca da kalsın */
    memset(&g, 0, sizeof g);
    g.best = best;
    g.lives = LIVES;
    g.wave_left = WAVE_SECONDS * FPS;
    g.state = ST_TITLE;
    cur_map = 0;
    rng_state ^= (uint32_t)arch_cycles() | 1;

    uint64_t hz = arch_cycles_per_second();
    uint64_t step = hz / FPS ? hz / FPS : 1;
    kprintf("Böcek Avı başladı (WASD: yürü, oklar: ateş, Esc: çık).\n");

    uint64_t next = arch_cycles(), fps_t = next;
    uint32_t frames = 0, fps = 0;

    bool enter = false, r = false;      /* Bir sonraki oyun adımına kadar bekleyen tuşlar */
    for (;;) {
        if (!read_keys(&enter, &r))
            break;

        /* Sabit adım: geride kalındıysa en fazla 4 adım yetiş */
        uint64_t now = arch_cycles();
        int steps = 0;
        while (now >= next && steps < 4) {
            update(enter, r);
            enter = r = false;
            next += step;
            steps++;
        }
        if (now >= next)
            next = now + step;          /* Çok geride kaldık: yetişmeye çalışma */

        draw(fps);
        fb_present(off_x, off_y, view_w, view_h, frame, MAX_W);

        frames++;
        if (now - fps_t >= hz) {
            fps = frames;
            frames = 0;
            fps_t = now;
        }
        while (arch_cycles() < next)
            arch_wait_for_interrupt();
    }

    arch_speaker_off();
    fbcon_redraw();
    kprintf("Böcek Avı kapatıldı: skor %u, dalga %d/%d, vurulan böcek %u.\n",
            g.score, g.wave + 1, WAVES, g.kills);
}
