/*
 * fbcon.c — Framebuffer metin konsolu (mimariden bağımsız).
 *
 * Ekrandaki her hücrenin (glif + renk) bir kopyası cells[] dizisinde tutulur.
 * Kaydırmada framebuffer'ı okuyup kopyalamak yerine (cihaz belleğinden okuma
 * yavaştır) bu diziyi bir satır yukarı kaydırıp YALNIZCA değişen hücreleri
 * yeniden çizeriz; boşluklar çoğunlukla aynı kaldığı için iş çok azalır.
 */
#include "fbcon.h"
#include "fb.h"
#include "font.h"
#include "utf8.h"

/* Statik hücre tablosunun sınırı (heap yok). 1280x800 / 8x16 = 160x50.
 * Daha büyük ekranlarda fazlası kullanılmaz. */
#define MAX_COLS   256
#define MAX_ROWS   128
#define TAB_WIDTH  8
#define MAX_PARAMS 8

/* Palet: 0-15 standart ANSI/VGA renkleri, 16-17 konsolun varsayılanları */
enum { COLOR_DEFAULT_FG = 16, COLOR_DEFAULT_BG = 17, PALETTE_SIZE = 18 };

static const uint8_t palette_rgb[PALETTE_SIZE][3] = {
    { 0x00, 0x00, 0x00 }, { 0xAA, 0x00, 0x00 }, { 0x00, 0xAA, 0x00 }, { 0xAA, 0x55, 0x00 },
    { 0x00, 0x00, 0xAA }, { 0xAA, 0x00, 0xAA }, { 0x00, 0xAA, 0xAA }, { 0xAA, 0xAA, 0xAA },
    { 0x55, 0x55, 0x55 }, { 0xFF, 0x55, 0x55 }, { 0x55, 0xFF, 0x55 }, { 0xFF, 0xFF, 0x55 },
    { 0x55, 0x55, 0xFF }, { 0xFF, 0x55, 0xFF }, { 0x55, 0xFF, 0xFF }, { 0xFF, 0xFF, 0xFF },
    { 0xD0, 0xD0, 0xD0 },   /* Varsayılan yazı: açık gri */
    { 0x10, 0x20, 0x40 },   /* Varsayılan zemin: lacivert */
};

struct cell {
    uint16_t glyph;     /* Font glif numarası */
    uint8_t fg, bg;     /* Palet indeksleri */
};

static struct cell cells[MAX_ROWS][MAX_COLS];
static uint32_t palette[PALETTE_SIZE];  /* Framebuffer piksel formatında */
static uint32_t cols, rows;             /* Izgara boyutu */
static uint32_t cell_w, cell_h;         /* Hücre boyutu = font boyutu */
static uint32_t cur_x, cur_y;           /* İmleç (sütun, satır) */
static uint8_t cur_fg, cur_bg;
static bool bold;
static uint16_t blank_glyph;            /* Boşluk karakterinin glifi */
static bool active;

/* Bayt akışını çözmek için durum: UTF-8 ve ANSI escape ayrıştırıcı */
static struct utf8_decoder utf8;
static enum { ST_NORMAL, ST_ESC, ST_CSI } esc_state;
static uint32_t params[MAX_PARAMS];
static int nparams;

static void draw_cell(uint32_t r, uint32_t c)
{
    const struct cell *ce = &cells[r][c];
    fb_blit_mono(c * cell_w, r * cell_h, cell_w, cell_h,
                 font_glyph_bitmap(ce->glyph), font_bytes_per_row(),
                 palette[ce->fg], palette[ce->bg]);
}

static bool cell_equal(const struct cell *a, const struct cell *b)
{
    return a->glyph == b->glyph && a->fg == b->fg && a->bg == b->bg;
}

/* Hücreyi değiştirir; ekrandaki ile aynıysa çizmez. */
static void set_cell(uint32_t r, uint32_t c, struct cell ce)
{
    if (cell_equal(&cells[r][c], &ce))
        return;
    cells[r][c] = ce;
    draw_cell(r, c);
}

static struct cell blank_cell(void)
{
    return (struct cell){ blank_glyph, cur_fg, cur_bg };
}

static void clear_display(void)
{
    /* Ekranı ve hücre tablosunu aynı boş duruma getir. */
    fb_clear(palette[cur_bg]);
    for (uint32_t r = 0; r < rows; r++)
        for (uint32_t c = 0; c < cols; c++)
            cells[r][c] = blank_cell();
}

/* Tüm satırları bir yukarı kaydır, en alt satırı boşalt. */
static void scroll_up(void)
{
    for (uint32_t r = 0; r + 1 < rows; r++)
        for (uint32_t c = 0; c < cols; c++)
            set_cell(r, c, cells[r + 1][c]);
    for (uint32_t c = 0; c < cols; c++)
        set_cell(rows - 1, c, blank_cell());
}

static void newline(void)
{
    cur_x = 0;
    if (++cur_y == rows) {
        scroll_up();
        cur_y = rows - 1;
    }
}

static void put_glyph(uint32_t cp)
{
    if (cur_x >= cols)  /* Satır doldu: alt satıra kaydır (otomatik satır kaydırma) */
        newline();
    /* "Parlak" (bold): 0-7 renkleri 8-15'teki parlak karşılıklarına çevir. */
    uint8_t fg = (bold && cur_fg < 8) ? cur_fg + 8 : cur_fg;
    set_cell(cur_y, cur_x, (struct cell){ (uint16_t)font_glyph_index(cp), fg, cur_bg });
    cur_x++;
}

static void put_codepoint(uint32_t cp)
{
    switch (cp) {
    case '\n':
        newline();
        break;
    case '\r':
        cur_x = 0;
        break;
    case '\t':
        do
            put_glyph(' ');
        while (cur_x % TAB_WIDTH != 0 && cur_x < cols);
        break;
    case '\b':
        if (cur_x > 0)
            cur_x--;
        break;
    default:
        if (cp >= 0x20 && cp != 0x7F)  /* Diğer kontrol karakterlerini yok say */
            put_glyph(cp);
        break;
    }
}

/* SGR (Select Graphic Rendition): \033[...m dizisindeki renk komutları */
static void apply_sgr(void)
{
    if (nparams == 0) {  /* \033[m = \033[0m */
        params[0] = 0;
        nparams = 1;
    }
    for (int i = 0; i < nparams; i++) {
        uint32_t p = params[i];
        if (p == 0) {
            cur_fg = COLOR_DEFAULT_FG;
            cur_bg = COLOR_DEFAULT_BG;
            bold = false;
        } else if (p == 1) {
            bold = true;
        } else if (p == 22) {
            bold = false;
        } else if (p >= 30 && p <= 37) {
            cur_fg = (uint8_t)(p - 30);
        } else if (p == 39) {
            cur_fg = COLOR_DEFAULT_FG;
        } else if (p >= 40 && p <= 47) {
            cur_bg = (uint8_t)(p - 40);
        } else if (p == 49) {
            cur_bg = COLOR_DEFAULT_BG;
        } else if (p >= 90 && p <= 97) {
            cur_fg = (uint8_t)(p - 90 + 8);
        } else if (p >= 100 && p <= 107) {
            cur_bg = (uint8_t)(p - 100 + 8);
        }
        /* Diğer SGR kodları (altı çizili, 256 renk ...) yok sayılır. */
    }
}

/* ---------------- İmleç ----------------
 *
 * İmleç, altındaki hücrenin yazı ve zemin rengi yer değiştirmiş hâlidir. cells[]'e
 * hiç yazılmaz; silmek için hücreyi olduğu gibi yeniden çizmek yeter.
 *
 * Kesme ile ana döngü aynı anda çizmesin diye kural: ana döngü ekrana dokunmadan
 * önce cursor_shown'u kapatır, işi bitince açar. Kapalıyken kesme hiçbir şey yapmaz.
 */
static volatile bool cursor_shown;      /* İmleç kullanımda mı */
static volatile bool cursor_lit;        /* Şu an ekranda yanıyor mu */

static void draw_cursor(bool lit)
{
    uint32_t c = cur_x < cols ? cur_x : cols - 1;   /* Satır doluysa son hücrede dur */
    const struct cell *ce = &cells[cur_y][c];
    fb_blit_mono(c * cell_w, cur_y * cell_h, cell_w, cell_h,
                 font_glyph_bitmap(ce->glyph), font_bytes_per_row(),
                 palette[lit ? ce->bg : ce->fg], palette[lit ? ce->fg : ce->bg]);
    cursor_lit = lit;
}

void fbcon_cursor_show(void)
{
    if (!active || cursor_shown)
        return;
    draw_cursor(true);
    cursor_shown = true;
}

void fbcon_cursor_hide(void)
{
    if (!cursor_shown)
        return;
    cursor_shown = false;
    if (cursor_lit)
        draw_cursor(false);
}

void fbcon_cursor_blink(void)
{
    if (cursor_shown)
        draw_cursor(!cursor_lit);
}

static void put_byte(uint8_t b)
{

    switch (esc_state) {
    case ST_ESC:
        /* ESC'den sonra '[' gelirse CSI dizisi başlar; başka şey desteklenmiyor. */
        if (b == '[') {
            esc_state = ST_CSI;
            nparams = 0;
        } else {
            esc_state = ST_NORMAL;
        }
        return;

    case ST_CSI:
        if (b >= '0' && b <= '9') {
            if (nparams == 0)
                params[nparams++] = 0;
            if (params[nparams - 1] < 10000)  /* Taşmayı önle */
                params[nparams - 1] = params[nparams - 1] * 10 + (b - '0');
        } else if (b == ';') {
            if (nparams == 0)
                params[nparams++] = 0;        /* Boş ilk parametre = 0 */
            if (nparams < MAX_PARAMS)
                params[nparams++] = 0;
        } else if (b >= 0x40 && b <= 0x7E) {  /* Son bayt: komut harfi */
            if (b == 'm')
                apply_sgr();
            else if (b == 'J' && nparams == 1 && params[0] == 2)
                clear_display();
            else if (b == 'H' && nparams == 0)
                cur_x = cur_y = 0;
            esc_state = ST_NORMAL;
        }
        /* Diğer baytlar ('?' gibi ara karakterler) yok sayılır. */
        return;

    case ST_NORMAL:
        break;
    }

    if (b == 0x1B) {  /* ESC */
        esc_state = ST_ESC;
        return;
    }

    uint32_t cps[2];
    int n = utf8_feed(&utf8, b, cps);
    for (int i = 0; i < n; i++)
        put_codepoint(cps[i]);
}

void fbcon_putc(char ch)
{
    if (!active)
        return;
    /* Önce imleci sil, sonra yaz, sonra yeni yerine çiz: eski yerinde iz kalmaz. */
    bool shown = cursor_shown;
    fbcon_cursor_hide();
    put_byte((uint8_t)ch);
    if (shown)
        fbcon_cursor_show();
}

bool fbcon_init(void)
{
    cell_w = font_width();
    cell_h = font_height();
    if (fb_width() == 0 || cell_w == 0 || cell_h == 0)
        return false;

    cols = fb_width() / cell_w;
    rows = fb_height() / cell_h;
    if (cols > MAX_COLS)
        cols = MAX_COLS;
    if (rows > MAX_ROWS)
        rows = MAX_ROWS;
    if (cols == 0 || rows == 0)
        return false;

    for (int i = 0; i < PALETTE_SIZE; i++)
        palette[i] = fb_rgb(palette_rgb[i][0], palette_rgb[i][1], palette_rgb[i][2]);

    cur_x = cur_y = 0;
    cur_fg = COLOR_DEFAULT_FG;
    cur_bg = COLOR_DEFAULT_BG;
    bold = false;
    blank_glyph = (uint16_t)font_glyph_index(' ');

    clear_display();
    active = true;
    return true;
}

void fbcon_redraw(void)
{
    if (!active)
        return;
    for (uint32_t r = 0; r < rows; r++)
        for (uint32_t c = 0; c < cols; c++)
            draw_cell(r, c);
}

/* Konsol görüntüsünün (x, y) pikseli. Ekrandan okumayız, hücrelerden hesaplarız. */
static uint32_t console_pixel(uint32_t x, uint32_t y)
{
    uint32_t c = x / cell_w, r = y / cell_h;
    if (c >= cols || r >= rows)
        return 0;
    const struct cell *ce = &cells[r][c];
    const uint8_t *bits = font_glyph_bitmap(ce->glyph) + (y % cell_h) * font_bytes_per_row();
    bool on = bits[(x % cell_w) / 8] & (0x80 >> (x % cell_w % 8));
    const uint8_t *rgb = palette_rgb[on ? ce->fg : ce->bg];
    return (uint32_t)rgb[0] << 16 | (uint32_t)rgb[1] << 8 | rgb[2];
}

void fbcon_thumbnail(uint32_t *out, uint32_t w, uint32_t h)
{
    uint32_t sw = fb_width(), sh = fb_height();
    for (uint32_t y = 0; y < h; y++) {
        for (uint32_t x = 0; x < w; x++) {
            /* Hedef piksel başına 2x2 örnek al ve ortala: küçülen yazı okunaklı kalır. */
            uint32_t x0 = x * sw / w, x1 = (2 * x + 1) * sw / (2 * w);
            uint32_t y0 = y * sh / h, y1 = (2 * y + 1) * sh / (2 * h);
            uint32_t p[4] = { console_pixel(x0, y0), console_pixel(x1, y0),
                              console_pixel(x0, y1), console_pixel(x1, y1) };
            uint32_t rb = 0, g = 0;
            for (int i = 0; i < 4; i++) {
                rb += p[i] & 0xFF00FF;
                g += p[i] & 0x00FF00;
            }
            out[y * w + x] = (rb >> 2 & 0xFF00FF) | (g >> 2 & 0x00FF00);
        }
    }
}

uint32_t fbcon_cols(void)
{
    return cols;
}

uint32_t fbcon_rows(void)
{
    return rows;
}
