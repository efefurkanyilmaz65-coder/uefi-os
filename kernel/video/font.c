/*
 * font.c — PSF1/PSF2 font ayrıştırıcı ve Unicode → glif eşlemesi.
 *
 * Henüz bellek ayırıcı (heap) yok; tüm tablolar statik dizilerde.
 */
#include "font.h"
#include "utf8.h"

/* --- PSF1 --- */
#define PSF1_MAGIC0       0x36
#define PSF1_MAGIC1       0x04
#define PSF1_MODE512      0x01    /* 256 yerine 512 glif */
#define PSF1_MODEHASTAB   0x02    /* Unicode tablosu var */
#define PSF1_MODESEQ      0x04    /* Unicode tablosu dizi (sequence) içeriyor */
#define PSF1_SEPARATOR    0xFFFF  /* Bir glifin girdileri bitti */
#define PSF1_STARTSEQ     0xFFFE  /* Bileşik dizi başlıyor (ör. harf + aksan) */

/* --- PSF2 --- */
#define PSF2_MAGIC        0x864AB572u
#define PSF2_HAS_TABLE    0x01
#define PSF2_SEPARATOR    0xFF    /* UTF-8'de hiç görünmeyen baytlar seçilmiş */
#define PSF2_STARTSEQ     0xFE

/* Eşleme tablosunun kapasitesi (Uni2 fontlarında ~800 girdi var). */
#define FONT_MAP_MAX      2048

static struct {
    const uint8_t *glyphs;  /* İlk glifin bit haritası */
    uint32_t count;         /* Glif sayısı */
    uint32_t width, height; /* Piksel */
    uint32_t bytes_per_row; /* (width + 7) / 8 */
    uint32_t glyph_size;    /* Bir glifin bayt sayısı = height * bytes_per_row */
    bool has_table;         /* Unicode tablosu var mı (yoksa kod noktası = glif no) */
} font;

/* Kod noktasına göre SIRALI tutulur; arama ikili arama (binary search) ile. */
static struct map_entry {
    uint32_t cp;
    uint32_t glyph;
} map[FONT_MAP_MAX];
static uint32_t map_count;
static uint32_t fallback_glyph;
static bool loaded;

/* Hizasız olabilecek adreslerden little-endian okuma (bayt bayt: hiçbir
 * mimaride hizalama hatası vermez, endian'dan bağımsızdır). */
static uint16_t read16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

static uint32_t read32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

/* İkili arama: cp varsa indeksini, yoksa ekleneceği yeri döner. */
static uint32_t map_search(uint32_t cp, bool *found)
{
    uint32_t lo = 0, hi = map_count;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        if (map[mid].cp < cp)
            lo = mid + 1;
        else
            hi = mid;
    }
    *found = lo < map_count && map[lo].cp == cp;
    return lo;
}

/* Sıralı ekleme. Aynı karakter iki glifte geçiyorsa ilki kalır. */
static void map_add(uint32_t cp, uint32_t glyph)
{
    bool found;
    uint32_t pos = map_search(cp, &found);
    if (found || map_count == FONT_MAP_MAX)
        return;
    for (uint32_t i = map_count; i > pos; i--)
        map[i] = map[i - 1];
    map[pos] = (struct map_entry){ cp, glyph };
    map_count++;
}

static bool parse_psf1(const uint8_t *d, size_t size)
{
    uint8_t mode = d[2];
    font.count = (mode & PSF1_MODE512) ? 512 : 256;
    font.width = 8;
    font.height = d[3];
    font.bytes_per_row = 1;
    font.glyph_size = font.height;
    font.glyphs = d + 4;
    font.has_table = (mode & (PSF1_MODEHASTAB | PSF1_MODESEQ)) != 0;

    size_t table_off = 4 + (size_t)font.count * font.glyph_size;
    if (font.height == 0 || table_off > size)
        return false;

    /* Unicode tablosu: her glif için UTF-16 (2 bayt) değerler listesi,
     * PSF1_SEPARATOR ile biter. PSF1_STARTSEQ'ten sonrakiler bileşik
     * dizilerdir (tek karakter değil); onları atlıyoruz. */
    if (font.has_table) {
        uint32_t glyph = 0;
        bool in_seq = false;
        for (size_t off = table_off; off + 1 < size && glyph < font.count; off += 2) {
            uint16_t v = read16(d + off);
            if (v == PSF1_SEPARATOR) {
                glyph++;
                in_seq = false;
            } else if (v == PSF1_STARTSEQ) {
                in_seq = true;
            } else if (!in_seq) {
                map_add(v, glyph);
            }
        }
    }
    return true;
}

static bool parse_psf2(const uint8_t *d, size_t size)
{
    if (size < 32)
        return false;
    uint32_t header_size = read32(d + 8);
    uint32_t flags = read32(d + 12);
    font.count = read32(d + 16);
    font.glyph_size = read32(d + 20);
    font.height = read32(d + 24);
    font.width = read32(d + 28);
    font.bytes_per_row = (font.width + 7) / 8;
    font.glyphs = d + header_size;
    font.has_table = (flags & PSF2_HAS_TABLE) != 0;

    /* Başlıktaki değerler tutarlı mı? Bozuk dosyada dışarı taşmayalım. */
    if (font.width == 0 || font.height == 0 ||
        font.glyph_size != font.height * font.bytes_per_row ||
        (uint64_t)header_size + (uint64_t)font.count * font.glyph_size > size)
        return false;

    /* Unicode tablosu: her glif için UTF-8 karakterler, PSF2_SEPARATOR ile biter. */
    if (font.has_table) {
        size_t off = header_size + (size_t)font.count * font.glyph_size;
        struct utf8_decoder dec = { 0 };
        uint32_t glyph = 0;
        bool in_seq = false;
        for (; off < size && glyph < font.count; off++) {
            uint8_t b = d[off];
            if (b == PSF2_SEPARATOR) {
                glyph++;
                in_seq = false;
                dec = (struct utf8_decoder){ 0 };
            } else if (b == PSF2_STARTSEQ) {
                in_seq = true;
            } else {
                uint32_t cps[2];
                int n = utf8_feed(&dec, b, cps);
                for (int i = 0; i < n && !in_seq; i++)
                    map_add(cps[i], glyph);
            }
        }
    }
    return true;
}

bool font_load(const void *data, size_t size)
{
    const uint8_t *d = data;
    bool ok = false;

    loaded = false;
    map_count = 0;
    if (size >= 4 && d[0] == PSF1_MAGIC0 && d[1] == PSF1_MAGIC1)
        ok = parse_psf1(d, size);
    else if (size >= 4 && read32(d) == PSF2_MAGIC)
        ok = parse_psf2(d, size);
    if (!ok)
        return false;

    loaded = true;
    /* Fontta olmayan karakterler için yedek: önce "�", yoksa "?", yoksa glif 0. */
    fallback_glyph = 0;
    if (font_has(UTF8_REPLACEMENT))
        fallback_glyph = font_glyph_index(UTF8_REPLACEMENT);
    else if (font_has('?'))
        fallback_glyph = font_glyph_index('?');
    return true;
}

bool font_has(uint32_t cp)
{
    if (!loaded)
        return false;
    if (!font.has_table)
        return cp < font.count;
    bool found;
    map_search(cp, &found);
    return found;
}

uint32_t font_glyph_index(uint32_t cp)
{
    if (!loaded)
        return 0;
    if (!font.has_table)
        return cp < font.count ? cp : fallback_glyph;
    bool found;
    uint32_t pos = map_search(cp, &found);
    return found ? map[pos].glyph : fallback_glyph;
}

const uint8_t *font_glyph_bitmap(uint32_t index)
{
    if (index >= font.count)
        index = fallback_glyph;
    return font.glyphs + (size_t)index * font.glyph_size;
}

uint32_t font_width(void)
{
    return loaded ? font.width : 0;
}

uint32_t font_height(void)
{
    return loaded ? font.height : 0;
}

uint32_t font_bytes_per_row(void)
{
    return font.bytes_per_row;
}
