/*
 * piano.c — Klavyeden çalınan piyano (PC hoparlörü + düşen notalar).
 *
 * Ses kartı sürücüsü yok: anakarttaki PIT zamanlayıcısının 2. kanalı kare dalga
 * üretir, port 0x61 bu dalgayı hoparlöre bağlar (arch/x86_64/drivers/pcspk.c).
 * Bir nota çalmak = PIT'e 1193182 / frekans bölenini yazmak.
 *
 * Amaç donanımı görünür kılmak. Ekranın üstünde üç panel var:
 *   - Frekans: istenen frekans, PIT'in tam sayı böleniyle üretebildiği frekans ve
 *     GERİ ÖLÇÜM: PIT'in çıkış biti (port 0x61 bit 5) okunup yükselen kenarlar
 *     TSC ile zamanlanır. Yazdığımız değerin donanımda gerçekten o frekansı
 *     ürettiğini böyle doğrularız.
 *   - Port G/Ç: son notada işlemcinin hangi porta hangi baytı yazdığı.
 *   - Tuş kodları: klavyeden gelen ham baytlar (basma / bırakma).
 * Altında nota şeridi ve 4 oktavlık piyano (Do3–Si6) var.
 *
 * Tuşlar (Türkçe Q klavyede yerleriyle; tuşun yeri önemli, harfi değil):
 *   A S D F G H J K L Ş İ ,   beyaz tuşlar (Do Re Mi Fa Sol La Si Do ...)
 *   W E   T Y U   O P   Ü     siyah tuşlar (diyezler)
 *   Z / X  oktav aşağı / yukarı   1  zamanlama testi (Mozart, Rondo alla Turca)
 *   Boşluk  durdur                Esc  çık
 *
 * Tuşlar ham tuş kodlarıyla (scancode set 1) okunur, çünkü piyano tuşun
 * BIRAKILDIĞINI da bilmek zorunda; keyboard_read_event yalnızca basmaları verir.
 * Zamanlama TSC ile yapılır (arch_cycles); zamanlayıcı kesmesi gerekmez.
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

#define RGB(r, g, b) (((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b))

/* ------------------------------------------------------------ çizim */

static uint32_t vw, vh;                 /* Kullanılan alan (tampon en fazla 1280x800) */

static void rect(int x, int y, int w, int h, uint32_t c)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > (int)vw) w = (int)vw - x;
    if (y + h > (int)vh) h = (int)vh - y;
    if (w <= 0 || h <= 0)
        return;
    for (int j = 0; j < h; j++) {
        uint32_t *row = &demo_frame[(size_t)(y + j) * DEMO_MAX_W + (unsigned)x];
        for (int i = 0; i < w; i++)
            row[i] = c;
    }
}

static inline void plot(int x, int y, uint32_t c)
{
    if ((unsigned)x < vw && (unsigned)y < vh)
        demo_frame[(size_t)y * DEMO_MAX_W + (unsigned)x] = c;
}

/* Rengi 0-256 arası bir katsayıyla karartır. */
static uint32_t scale(uint32_t c, uint32_t k)
{
    return (((c >> 16 & 0xFF) * k >> 8) << 16) | (((c >> 8 & 0xFF) * k >> 8) << 8) | ((c & 0xFF) * k >> 8);
}

/* UTF-8 metni konsol fontuyla yazar (zemin şeffaf). Yazılan genişliği döndürür. */
static int text(int x, int y, const char *s, uint32_t color)
{
    struct utf8_decoder d = { 0 };
    uint32_t w = font_width(), h = font_height(), bpr = font_bytes_per_row();
    int x0 = x;

    for (; *s; s++) {
        uint32_t cps[2];
        int n = utf8_feed(&d, (uint8_t)*s, cps);
        for (int k = 0; k < n; k++) {
            const uint8_t *g = font_glyph_bitmap(font_glyph_index(cps[k]));
            for (uint32_t row = 0; row < h; row++)
                for (uint32_t col = 0; col < w; col++)
                    if (g[row * bpr + (col >> 3)] & (0x80 >> (col & 7)))
                        plot(x + (int)col, y + (int)row, color);
            x += (int)w;
        }
    }
    return x - x0;
}

static int text_width(const char *s)
{
    int n = 0;
    for (; *s; s++)
        if (((uint8_t)*s & 0xC0) != 0x80)   /* UTF-8 devam baytlarını sayma */
            n++;
    return n * (int)font_width();
}

/* ------------------------------------------------------------ notalar */

/* MIDI numaralandırması: 60 = Do4 (orta Do), 69 = La4 = 440 Hz. */
#define FIRST_NOTE 48                   /* Do3 */
#define LAST_NOTE  95                   /* Si6 */
#define NUM_WHITE  28                   /* 4 oktav x 7 beyaz tuş */

/* 4. oktavın frekansları, yüzde bir Hz (eşit tamperaman, La4 = 440 Hz).
 * Bir oktav yukarısı frekansın iki katı: diğer oktavlar kaydırmayla bulunur. */
static const uint32_t octave4_centi_hz[12] = {
    26163, 27718, 29366, 31113, 32963, 34923, 36999, 39200, 41530, 44000, 46616, 49388,
};
static const char *const solfej[12] = {
    "Do", "Do#", "Re", "Re#", "Mi", "Fa", "Fa#", "Sol", "Sol#", "La", "La#", "Si",
};
static const char *const letter[12] = {
    "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B",
};

static uint32_t note_centi_hz(int m)
{
    int oct = m / 12 - 1;
    uint32_t f = octave4_centi_hz[m % 12];
    return oct >= 4 ? f << (oct - 4) : f >> (4 - oct);
}

static bool is_black(int m)
{
    int n = m % 12;
    return n == 1 || n == 3 || n == 6 || n == 8 || n == 10;
}

/* ------------------------------------------------------------ klavye eşlemesi */

/* Tuş kodu (set 1) → Do'dan itibaren yarım ses + 1 (0 = nota değil).
 * Alt sıra beyaz tuşlar, üst sıradaki tuşlar aradaki siyah tuşlar; gerçek
 * piyanoda siyah tuş olmayan yerdeki (R, I, Ğ) tuşlar boş. */
static const uint8_t sc_semitone[0x40] = {
    [0x1E] = 1,  [0x11] = 2,  [0x1F] = 3,  [0x12] = 4,  [0x20] = 5,   /* A W S E D */
    [0x21] = 6,  [0x14] = 7,  [0x22] = 8,  [0x15] = 9,  [0x23] = 10,  /* F T G Y H */
    [0x16] = 11, [0x24] = 12, [0x25] = 13, [0x18] = 14, [0x26] = 15,  /* U J K O L */
    [0x19] = 16, [0x27] = 17, [0x28] = 18, [0x1B] = 19, [0x2B] = 20,  /* P Ş İ Ü , */
};
#define NUM_KEYS 20
static const char *const key_label[NUM_KEYS] = {
    "A", "W", "S", "E", "D", "F", "T", "G", "Y", "H",
    "U", "J", "K", "O", "L", "P", "Ş", "İ", "Ü", ",",
};

#define SC_ESC    0x01
#define SC_1      0x02
#define SC_Z      0x2C
#define SC_X      0x2D
#define SC_SPACE  0x39

/* ------------------------------------------------------------ Rondo alla Turca */

/* W. A. Mozart, Piyano Sonatı No. 11 (K. 331), 3. bölüm "Alla Turca" (1783).
 * İlk bölümün sağ el ezgisi, tek sesli ve sadeleştirilmiş. {nota, onaltılık
 * sayısı}; nota 0 = sus. */
struct score_note { uint8_t note, len; };
static const struct score_note rondo[] = {
    {71,1},{69,1},{68,1},{69,1},                                     /* Si La Sol# La */
    {72,2},{0,2},{74,1},{72,1},{71,1},{72,1},
    {76,2},{0,2},{77,1},{76,1},{75,1},{76,1},
    {83,1},{81,1},{80,1},{81,1},{83,1},{81,1},{80,1},{81,1},
    {84,4},{81,2},{84,2},
    {83,2},{81,2},{79,2},{81,2},
    {83,2},{81,2},{79,2},{81,2},
    {83,2},{81,2},{79,2},{78,2},
    {76,4},
    {71,1},{69,1},{68,1},{69,1},                                     /* Tekrar */
    {72,2},{0,2},{74,1},{72,1},{71,1},{72,1},
    {76,2},{0,2},{77,1},{76,1},{75,1},{76,1},
    {83,1},{81,1},{80,1},{81,1},{83,1},{81,1},{80,1},{81,1},
    {84,4},{81,2},{84,2},
    {81,2},{83,2},{84,2},{83,2},                                     /* Kapanış */
    {81,2},{80,2},{81,2},{76,2},
    {77,2},{74,2},{72,2},{71,2},
    {69,8},
};
#define SIXTEENTH_MS 115

/* ------------------------------------------------------------ olaylar */

/* Zaman çizelgesindeki bir nota: başlangıç ve süre (ms). */
struct note_event { uint8_t note; uint32_t start, dur; };

#define MAX_EVENTS 256
static struct note_event song[MAX_EVENTS];   /* Şu an çalınan parça */
static int song_len;

/* Klavyeden çalınıp yukarı yükselen notalar (halka tampon). */
struct trail { uint8_t note; bool held; uint32_t on, off; };
#define MAX_TRAILS 64
static struct trail trails[MAX_TRAILS];
static int trail_next;

enum mode { MODE_FREE, MODE_SONG };

static struct {
    int octave;                         /* A tuşunun Do'su: 3..5 */
    bool held[NUM_KEYS];                /* Basılı tuşlar */
    uint8_t held_note[NUM_KEYS];        /* Basıldığı andaki nota (oktav sonra değişse de) */
    int held_trail[NUM_KEYS];
    uint32_t press_order[NUM_KEYS];     /* Son basılan çalar (tek sesli) */
    uint32_t press_count;
    enum mode mode;
    uint32_t play_t0;                   /* Parçanın 0. ms'inin tuşa değdiği an */
    int sounding;                       /* Şu an hoparlördeki nota (0 = sessiz) */
    uint32_t divisor;
    uint32_t measured_centi_hz;         /* Geri ölçüm (0 = ölçülemedi) */
    struct arch_io_write io[4];         /* Son notada yapılan port yazmaları */
    int io_len;
} st;

/* Son gelen ham tuş kodları (halka tampon, gösterim için). */
#define SC_LOG 5
static uint8_t sc_log[SC_LOG];
static int sc_log_len;
static uint64_t cycles_hz;

#define LEAD_MS 2200                    /* Düşen nota şeridin tepesinden tuşa bu sürede iner */

static void build_song(void)
{
    uint32_t t = 0;
    song_len = 0;
    for (size_t i = 0; i < sizeof rondo / sizeof rondo[0] && song_len < MAX_EVENTS; i++) {
        uint32_t len = rondo[i].len * SIXTEENTH_MS;
        if (rondo[i].note) {
            /* Notalar birbirine yapışmasın: sürenin %80'i çalar, kalanı sus. */
            song[song_len++] = (struct note_event){ rondo[i].note, t, len * 4 / 5 };
        }
        t += len;
    }
}

static void start_song(uint32_t now)
{
    build_song();
    st.mode = MODE_SONG;
    st.play_t0 = now + LEAD_MS;         /* İlk nota şeridin tepesinden başlasın */
}

static uint32_t song_end(void)
{
    uint32_t end = 0;
    for (int i = 0; i < song_len; i++)
        if (song[i].start + song[i].dur > end)
            end = song[i].start + song[i].dur;
    return end;
}

/* Parçada o an çalan nota (yoksa 0). */
static int song_note_at(uint32_t now)
{
    if (st.mode == MODE_FREE || now < st.play_t0)
        return 0;
    uint32_t t = now - st.play_t0;
    for (int i = 0; i < song_len; i++)
        if (t >= song[i].start && t < song[i].start + song[i].dur)
            return song[i].note;
    return 0;
}

/* Basılı tuşlardan en son basılanın notası (yoksa 0). */
static int live_note(void)
{
    int best = -1;
    for (int k = 0; k < NUM_KEYS; k++)
        if (st.held[k] && (best < 0 || st.press_order[k] > st.press_order[best]))
            best = k;
    return best < 0 ? 0 : st.held_note[best];
}

/* Geri ölçüm: PIT kanal 2'nin çıkış bitini sürekli okuyup yükselen kenarları
 * TSC ile zamanlar. En az 2 kenar ve ~15 ms, en çok 40 ms sürer.
 * Frekans = (kenar sayısı - 1) periyot / ilk ve son kenar arasındaki süre. */
static uint32_t measure_speaker(void)
{
    uint64_t t0 = arch_cycles(), first = 0, last = 0;
    uint64_t min_t = cycles_hz * 15 / 1000, max_t = cycles_hz * 40 / 1000;
    bool prev = arch_speaker_level();
    uint32_t edges = 0;

    for (;;) {
        uint64_t t = arch_cycles();
        if (t - t0 > max_t || (edges >= 3 && t - t0 > min_t))
            break;
        bool level = arch_speaker_level();
        if (level && !prev) {           /* Yükselen kenar */
            if (edges == 0)
                first = t;
            last = t;
            edges++;
        }
        prev = level;
    }
    if (edges < 2 || last == first)
        return 0;
    return (uint32_t)((uint64_t)(edges - 1) * cycles_hz * 100 / (last - first));
}

/* Hoparlörü olması gereken notaya getirir. Çok sık çağrılır, PIT'e yalnızca
 * nota değişince yazar. */
static void audio_tick(uint32_t now)
{
    if (st.mode != MODE_FREE && now > st.play_t0 + song_end() + 400)
        st.mode = MODE_FREE;            /* Parça bitti */

    int want = live_note();             /* Klavye parçanın önüne geçer */
    if (!want)
        want = song_note_at(now);
    if (want == st.sounding)
        return;
    st.sounding = want;
    if (want) {
        st.divisor = arch_speaker_tone(note_centi_hz(want));
        st.io_len = arch_speaker_trace(st.io, 4);
        st.measured_centi_hz = measure_speaker();
    } else {
        arch_speaker_off();
    }
}

static void key_down(int k, uint32_t now)
{
    if (st.held[k])
        return;                         /* Basılı tutunca gelen tekrarlar */
    int note = 12 * (st.octave + 1) + k;
    if (note > LAST_NOTE)
        return;
    st.held[k] = true;
    st.held_note[k] = (uint8_t)note;
    st.press_order[k] = ++st.press_count;

    struct trail *t = &trails[trail_next];
    *t = (struct trail){ (uint8_t)note, true, now, now };
    st.held_trail[k] = trail_next;
    trail_next = (trail_next + 1) % MAX_TRAILS;
}

static void key_up(int k, uint32_t now)
{
    if (!st.held[k])
        return;
    st.held[k] = false;
    struct trail *t = &trails[st.held_trail[k]];
    if (t->held && t->note == st.held_note[k]) {
        t->held = false;
        t->off = now;
    }
}

/* Tuş kodlarını işler. Esc'de false döner. */
static bool handle_input(uint32_t now)
{
    static bool extended;
    uint8_t sc;

    keyboard_poll();
    while (keyboard_pop_scancode(&sc)) {
        if (sc_log_len == SC_LOG) {         /* Gösterim: en yeni altta */
            for (int i = 1; i < SC_LOG; i++)
                sc_log[i - 1] = sc_log[i];
            sc_log_len--;
        }
        sc_log[sc_log_len++] = sc;
        if (sc == 0xE0) {               /* Ok tuşları vb.: piyanoda kullanılmıyor */
            extended = true;
            continue;
        }
        if (extended) {
            extended = false;
            continue;
        }
        bool release = sc & 0x80;
        uint8_t code = sc & 0x7F;
        if (code < sizeof sc_semitone && sc_semitone[code]) {
            if (release)
                key_up(sc_semitone[code] - 1, now);
            else
                key_down(sc_semitone[code] - 1, now);
            continue;
        }
        if (release)
            continue;
        switch (code) {
        case SC_ESC:
            return false;
        case SC_Z:
            if (st.octave > 3) st.octave--;
            break;
        case SC_X:
            if (st.octave < 5) st.octave++;
            break;
        case SC_1:
            start_song(now);
            break;
        case SC_SPACE:
            st.mode = MODE_FREE;
            break;
        default:
            break;
        }
    }
    return true;
}

/* ------------------------------------------------------------ yerleşim */

static int kb_x0, white_w, kb_top, kb_h, black_h;
static int roll_top, roll_bottom;
static int white_index[LAST_NOTE + 2];  /* Notanın solundaki beyaz tuş sayısı */

static void layout(void)
{
    white_w = (int)vw / NUM_WHITE;
    kb_x0 = ((int)vw - white_w * NUM_WHITE) / 2;
    kb_h = (int)vh * 18 / 100;
    black_h = kb_h * 62 / 100;
    kb_top = (int)vh - kb_h - 8;
    roll_top = 13 * ((int)font_height() + 4) + 8;    /* Üstte paneller */
    roll_bottom = kb_top - 2;

    int w = 0;
    for (int m = FIRST_NOTE; m <= LAST_NOTE + 1; m++) {
        white_index[m] = w;
        if (!is_black(m))
            w++;
    }
}

/* Notanın tuşunun yatay konumu ve genişliği. */
static void key_span(int m, int *x, int *w)
{
    if (!is_black(m)) {
        *x = kb_x0 + white_index[m] * white_w;
        *w = white_w;
    } else {
        *w = white_w * 60 / 100;
        *x = kb_x0 + white_index[m + 1] * white_w - *w / 2;
    }
}

#define COL_LIVE   RGB(255, 170, 60)    /* Klavyeden çalınan */
#define COL_SONG   RGB(80, 200, 255)    /* Parçadan çalan */

static void draw_bar(int m, int y_top, int y_bot, uint32_t c)
{
    if (m < FIRST_NOTE || m > LAST_NOTE)
        return;
    if (y_top < roll_top) y_top = roll_top;
    if (y_bot > roll_bottom) y_bot = roll_bottom;
    if (y_bot - y_top < 2)
        return;
    int x, w;
    key_span(m, &x, &w);
    rect(x + 2, y_top, w - 4, y_bot - y_top, c);
    rect(x + 2, y_top, w - 4, 2, ((c >> 1) & 0x7F7F7F) + 0x808080);   /* Açık üst kenar */
    rect(x + 2, y_top, 2, y_bot - y_top, scale(c, 200));
}

static void draw_roll(uint32_t now)
{
    /* Zemin: koyu, oktav başlarında (Do) ince çizgiler. */
    for (int y = roll_top; y < roll_bottom; y++) {
        uint32_t k = (uint32_t)(y - roll_top) * 256 / (uint32_t)(roll_bottom - roll_top);
        rect(0, y, (int)vw, 1, RGB(8 + 10 * k / 256, 10 + 12 * k / 256, 22 + 22 * k / 256));
    }
    for (int m = FIRST_NOTE; m <= LAST_NOTE; m += 12) {
        int x, w;
        key_span(m, &x, &w);
        rect(x, roll_top, 1, roll_bottom - roll_top, RGB(30, 36, 60));
    }

    int span = roll_bottom - roll_top;

    /* Düşen notalar: tuşa değdiği an çalar. */
    if (st.mode != MODE_FREE) {
        uint32_t c = COL_SONG;
        int32_t t = (int32_t)(now - st.play_t0);    /* Negatif olabilir: henüz başlamadı */
        for (int i = 0; i < song_len; i++) {
            int32_t a = (int32_t)song[i].start - t;  /* Tuşa kalan süre */
            int32_t b = a + (int32_t)song[i].dur;
            if (b < 0 || a > LEAD_MS)
                continue;
            int y_bot = roll_bottom - a * span / LEAD_MS;
            int y_top = roll_bottom - b * span / LEAD_MS;
            draw_bar(song[i].note, y_top, y_bot, c);
        }
    }

    /* Klavyeden çalınanlar: tuştan yukarı yükselir. */
    for (int i = 0; i < MAX_TRAILS; i++) {
        struct trail *tr = &trails[i];
        if (tr->note == 0)
            continue;
        uint32_t off = tr->held ? now : tr->off;
        int y_top = roll_bottom - (int)(now - tr->on) * span / LEAD_MS;
        int y_bot = roll_bottom - (int)(now - off) * span / LEAD_MS;
        if (y_bot < roll_top) {
            tr->note = 0;               /* Ekrandan çıktı */
            continue;
        }
        draw_bar(tr->note, y_top, y_bot, COL_LIVE);
    }

    /* Vuruş çizgisi */
    rect(0, roll_bottom - 2, (int)vw, 2, RGB(90, 110, 170));
}

static void draw_keyboard(int song_note)
{
    rect(0, kb_top - 2, (int)vw, kb_h + 10, RGB(20, 20, 28));

    int base = 12 * (st.octave + 1);
    for (int pass = 0; pass < 2; pass++) {          /* Önce beyazlar, üstüne siyahlar */
        for (int m = FIRST_NOTE; m <= LAST_NOTE; m++) {
            bool black = is_black(m);
            if (black != (pass == 1))
                continue;
            bool live = false;
            for (int k = 0; k < NUM_KEYS; k++)
                if (st.held[k] && st.held_note[k] == m)
                    live = true;
            uint32_t c = black ? RGB(28, 28, 34) : RGB(236, 236, 242);
            if (song_note == m)
                c = COL_SONG;
            if (live)
                c = COL_LIVE;

            int x, w;
            key_span(m, &x, &w);
            int h = black ? black_h : kb_h;
            if (black) {
                rect(x, kb_top, w, h, c);
            } else {
                rect(x + 1, kb_top, w - 2, h, c);
                rect(x + 1, kb_top + h - 6, w - 2, 6, scale(c, 200));   /* Alt kenar gölgesi */
            }

            /* Bu oktavda hangi bilgisayar tuşuna denk geliyor? */
            int k = m - base;
            if (k >= 0 && k < NUM_KEYS) {
                const char *lab = key_label[k];
                int tx = x + (w - text_width(lab)) / 2;
                int ty = kb_top + h - (int)font_height() - (black ? 6 : 12);
                text(tx, ty, lab, black ? RGB(220, 220, 230) : RGB(60, 60, 80));
            }
            if (m % 12 == 0) {                      /* Do'ların altına oktav */
                char lab[8];
                ksnprintf(lab, sizeof lab, "C%d", m / 12 - 1);
                text(x + 4, kb_top + black_h + 6, lab, RGB(140, 140, 160));
            }
        }
    }
}

/* 10 ms'lik kare dalga: PIT'in hoparlöre gönderdiği sinyal. */
static void draw_scope(int x, int y, int w, int h)
{
    rect(x, y, w, h, RGB(6, 18, 12));
    rect(x, y, w, 1, RGB(40, 90, 60));
    rect(x, y + h - 1, w, 1, RGB(40, 90, 60));
    for (int i = 1; i < 10; i++)                    /* 1 ms ızgara */
        rect(x + w * i / 10, y + 1, 1, h - 2, RGB(16, 40, 26));
    int mid = y + h / 2;
    if (!st.sounding) {
        rect(x, mid, w, 2, RGB(60, 200, 110));
        return;
    }
    /* Gerçek frekans: 1193182 / bölen. Yarım periyot sayısı tekse sinyal aşağıda. */
    uint64_t f_milli = 1193182000ull / st.divisor;  /* mHz */
    int hi = y + 8, lo = y + h - 10;
    int prev = -1;
    for (int px = 0; px < w; px++) {
        uint64_t t_us = (uint64_t)px * 10000 / (uint64_t)w;
        int level = (int)((t_us * f_milli * 2 / 1000000000ull) & 1);
        int yy = level ? lo : hi;
        if (prev >= 0 && prev != yy)
            rect(x + px, hi, 2, lo - hi + 2, RGB(60, 230, 120));
        rect(x + px, yy, 1, 2, RGB(60, 230, 120));
        prev = yy;
    }
}

/* Tuş kodunun açıklaması: hangi tuş, basma mı bırakma mı. */
static void describe_scancode(uint8_t sc, char *out, size_t n)
{
    if (sc == 0xE0) {
        ksnprintf(out, n, "0xE0  uzatma öneki (oklar vb.)");
        return;
    }
    uint8_t code = sc & 0x7F;
    const char *act = sc & 0x80 ? "bırak" : "bas  ";
    const char *name = "";
    char buf[24];
    if (code < sizeof sc_semitone && sc_semitone[code]) {
        int k = sc_semitone[code] - 1;
        ksnprintf(buf, sizeof buf, "%s (%s)", key_label[k], solfej[k % 12]);
        name = buf;
    } else if (code == SC_ESC)   name = "Esc";
    else if (code == SC_Z)       name = "Z (oktav -)";
    else if (code == SC_X)       name = "X (oktav +)";
    else if (code == SC_1)       name = "1 (Mozart)";
    else if (code == SC_SPACE)   name = "Boşluk";
    ksnprintf(out, n, "0x%02X  %s  %s", sc, act, name);
}

static const char *io_comment(const struct arch_io_write *w, int i)
{
    if (w->port == 0x43) return "PIT komutu: kanal 2, mod 3 (kare dalga)";
    if (w->port == 0x42) return i == 1 ? "bölenin düşük baytı" : "bölenin yüksek baytı";
    if (w->port == 0x61) return "bit0 kanal 2 sayar, bit1 hoparlöre bağlı";
    return "";
}

static void draw_header(uint32_t now, uint32_t fps)
{
    (void)now;
    int fh = (int)font_height(), ls = fh + 4;
    char line[160];
    const uint32_t c_title = RGB(235, 240, 255), c_head = RGB(140, 200, 255);
    const uint32_t c_val = RGB(255, 210, 120), c_dim = RGB(110, 120, 150), c_ok = RGB(120, 230, 140);
    rect(0, 0, (int)vw, roll_top, RGB(12, 14, 26));

    text(16, 10, "UEFI OS · Piyano · ses kartı yok: işlemci PIT zamanlayıcısını portlardan programlıyor",
         c_title);

    /* Sol panel: frekans ve geri ölçüm */
    int x = 16, y = 10 + ls + 8;
    text(x, y, "Frekans", c_head);
    y += ls;
    if (st.sounding) {
        int m = st.sounding;
        uint32_t want = note_centi_hz(m);
        uint32_t calc = (uint32_t)(119318200ull / st.divisor);
        ksnprintf(line, sizeof line, "Nota      %s%d (%s%d)", solfej[m % 12], m / 12 - 1,
                  letter[m % 12], m / 12 - 1);
        text(x, y, line, c_val); y += ls;
        ksnprintf(line, sizeof line, "İstenen   %u,%02u Hz", want / 100, want % 100);
        text(x, y, line, c_val); y += ls;
        ksnprintf(line, sizeof line, "PIT       1193182 / %u = %u,%02u Hz", st.divisor, calc / 100, calc % 100);
        text(x, y, line, c_val); y += ls;
        if (st.measured_centi_hz) {
            uint32_t meas = st.measured_centi_hz;
            uint32_t diff = meas > calc ? meas - calc : calc - meas;
            uint32_t err = (uint32_t)((uint64_t)diff * 10000 / calc);    /* yüzde, 2 hane */
            ksnprintf(line, sizeof line, "Ölçülen   %u,%02u Hz   fark %%%u,%02u", meas / 100, meas % 100,
                      err / 100, err % 100);
            text(x, y, line, err < 100 ? c_ok : RGB(255, 110, 110));
        } else {
            text(x, y, "Ölçülen   -", c_dim);
        }
        y += ls;
        text(x, y, "Ölçüm: port 0x61 bit 5 (PIT çıkışı) okunur,", c_dim); y += ls;
        text(x, y, "yükselen kenarlar TSC ile zamanlanır.", c_dim);
    } else {
        text(x, y, "Bir tuşa bas: A S D F G H J K L Ş İ ,", c_dim); y += ls;
        text(x, y, "Siyah tuşlar: W E T Y U O P Ü", c_dim); y += ls;
        text(x, y, "Basınca: bölen hesaplanır, PIT'e yazılır,", c_dim); y += ls;
        text(x, y, "sonra çıkış geri okunup frekans ölçülür.", c_dim);
    }

    /* Orta panel: port yazmaları */
    if (vw >= 1200) {
        x = 470; y = 10 + ls + 8;
        text(x, y, "Port G/Ç (son nota)", c_head);
        y += ls;
        if (st.io_len == 0)
            text(x, y, "Henüz yazma yok", c_dim);
        for (int i = 0; i < st.io_len; i++) {
            ksnprintf(line, sizeof line, "outb 0x%02X ← 0x%02X", st.io[i].port, st.io[i].value);
            int w = text(x, y, line, c_val);
            text(x + w + 16, y, io_comment(&st.io[i], i), c_dim);
            y += ls;
        }
        if (st.io_len >= 3) {
            ksnprintf(line, sizeof line, "bölen = 0x%02X%02X = %u", st.io[2].value, st.io[1].value, st.divisor);
            text(x, y, line, c_dim);
        }
        y += ls;
        text(x, y, st.sounding ? "Susunca: outb 0x61 ← bit0 ve bit1 temizlenir" : "Hoparlör kapalı (0x61 bit0-1 = 0)",
             c_dim);

        /* Sağ panel: kare dalga ve tuş kodları */
        int sw = 300, sx = (int)vw - sw - 16;
        draw_scope(sx, 10 + ls + 8, sw, 2 * fh + 10);
        text(sx, 10 + ls + 8 + 2 * fh + 14, "hoparlör sinyali, 10 ms", RGB(70, 140, 100));
        y = 10 + ls + 8 + 3 * fh + 26;
        text(sx, y, "Ham tuş kodları (set 1)", c_head);
        y += ls;
        for (int i = 0; i < sc_log_len; i++) {
            describe_scancode(sc_log[i], line, sizeof line);
            text(sx, y, line, i == sc_log_len - 1 ? c_val : c_dim);
            y += ls;
        }
    }

    /* Alt satır: mod ve tuşlar */
    y = roll_top - ls - 4;
    const char *mode = st.mode == MODE_SONG ? "zamanlama testi: Mozart, Rondo alla Turca (1783)" : "serbest çalış";
    ksnprintf(line, sizeof line, "Oktav %d   Mod: %s", st.octave, mode);
    int w = text(16, y, line, c_head);
    ksnprintf(line, sizeof line, "    Z/X: oktav   1: Mozart   Boşluk: durdur   Esc: çık   %u FPS", fps);
    text(16 + w, y, line, c_dim);
}

/* ------------------------------------------------------------ ana döngü */

void piano_demo(void)
{
    vw = fb_width() < DEMO_MAX_W ? fb_width() : DEMO_MAX_W;
    vh = fb_height() < DEMO_MAX_H ? fb_height() : DEMO_MAX_H;
    if (vw < 640 || vh < 400) {
        kprintf("Piyano için ekran en az 640x400 olmalı.\n");
        return;
    }
    uint32_t off_x = (fb_width() - vw) / 2, off_y = (fb_height() - vh) / 2;

    /* TSC ölçümü PIT kanal 2'yi kullanır: hoparlörden önce bitsin. */
    uint64_t hz = arch_cycles_per_second();
    uint64_t hz_ms = hz / 1000 ? hz / 1000 : 1;

    memset(&st, 0, sizeof st);
    memset(trails, 0, sizeof trails);
    st.octave = 4;
    sc_log_len = 0;
    cycles_hz = hz;
    layout();
    keyboard_init();
    kprintf("Piyano açıldı (PC hoparlörü, PIT kanal 2). Esc ile çıkılır.\n");

    uint64_t start = arch_cycles(), fps_t = start;
    uint32_t frames = 0, fps = 0;

    for (;;) {
        uint64_t frame_start = arch_cycles();
        uint32_t now = (uint32_t)((frame_start - start) / hz_ms);

        if (!handle_input(now))
            break;
        audio_tick(now);

        draw_header(now, fps);
        draw_roll(now);
        draw_keyboard(song_note_at(now));
        fb_present(off_x, off_y, vw, vh, demo_frame, DEMO_MAX_W);

        frames++;
        if (frame_start - fps_t >= hz) {
            fps = frames;
            frames = 0;
            fps_t = frame_start;
        }

        /* Kare arasında tuşları ve sesi sık sık yokla: notalar kare hızına
         * (~16 ms) bağlı kalmasın, ritim kaymasın. */
        while (arch_cycles() - frame_start < hz / 60) {
            uint32_t t = (uint32_t)((arch_cycles() - start) / hz_ms);
            if (!handle_input(t))
                goto done;
            audio_tick(t);
            arch_wait_for_interrupt();
        }
    }

done:
    arch_speaker_off();
    fbcon_redraw();
    kprintf("Piyano kapatıldı.\n");
}
