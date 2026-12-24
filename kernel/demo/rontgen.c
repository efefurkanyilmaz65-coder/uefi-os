/*
 * rontgen.c — "röntgen" komutu: RAM'i canlı görüntü olarak izle.
 *
 * Bayt görünümünde her kare bir bayttır: renk tonu bölgenin türü, parlaklık baytın
 * değeri. Bit görünümünde her nokta bir bittir; font bölgesinde harfler ham belleğin
 * içinden görünür. Her karede bir önceki okumayla karşılaştırılır, değişen bayt parlar.
 *
 * Yalnızca bellek haritasında RAM olan ve sayfa tablosunda bulunan adresler okunur.
 */
#include "arch.h"
#include "boot_info.h"
#include "demo.h"
#include "demo_text.h"
#include "font.h"
#include "keyboard.h"
#include "kprintf.h"
#include "ksym.h"
#include "shell.h"
#include "string.h"
#include "ui.h"

extern const uint8_t __kernel_start[], __kernel_text_end[], __data_start[], __kernel_end[];

/* Görüntü alanı: sol üst (0, TOP), VW x VH piksel. Sağda bilgi paneli. */
#define TOP      64
#define VW       1024
#define VH       640
#define MAX_ZOOM 16
#define BIT_PX   4                          /* Bit görünümünde bir bit 4x4 piksel */
#define STRIP_W  (8 * BIT_PX + 2)           /* Bir bayt genişliğinde sütun + boşluk */
#define STRIP_H  (VH / BIT_PX)              /* Sütundaki bayt sayısı: 160 = 10 harf */
#define HEAT_MAX 24                         /* Değişen bayt kaç kare parlasın */

/* Bölge sınıfları: bellek haritasındaki tür + çekirdeğin kendi bölümleri */
enum { NOT_RAM, USABLE, FIRMWARE, TEXT, RODATA, FONT, DATA, CLASS_COUNT };
static const struct { const char *name; uint32_t color; } classes[CLASS_COUNT] = {
    [NOT_RAM]  = { "RAM değil, okunmuyor",        0x303030 },
    [USABLE]   = { "Boş RAM",                     0x5B8CFF },
    [FIRMWARE] = { "Bellenimden kalan",           0xC07BFF },
    [TEXT]     = { "Çekirdek kodu (.text)",       0x40E0FF },
    [RODATA]   = { "Sabit veriler (.rodata)",     0xFFA040 },
    [FONT]     = { "Font (harflerin pikselleri)", 0xFFE640 },
    [DATA]     = { "Değişkenler ve yığın",        0x50FF90 },
};
static uint32_t colors[CLASS_COUNT][256];

static uint8_t previous[VW * VH];           /* Bir önceki karede okunan baytlar */
static uint8_t heat[VW * VH];               /* Değişen baytın kalan parlama süresi */
static char typed[64] __attribute__((aligned(64)));     /* Yazılan kelime burada durur */

static const struct boot_info *info;
static uint64_t ram_top;

static struct {
    uint64_t base;          /* Sol üst köşedeki adres */
    uint64_t cursor;
    int zoom;               /* Bayt başına piksel */
    bool bits;
    bool fresh;             /* Görünüm değişti: previous[] geçersiz */
} view;

static int classify(uint64_t address)
{
    /* Bölgeler ve sayfalar 4 KiB hizalı: son sayfanın cevabını hatırla. */
    static uint64_t last_page = ~0ull;
    static int last_class;
    uint64_t page = address >> 12;
    if (page != last_page) {
        last_page = page;
        last_class = NOT_RAM;
        for (uint64_t i = 0; i < info->mem_region_count; i++) {
            const struct mem_region *r = &info->mem_map[i];
            if (address < r->base || address - r->base >= r->length)
                continue;
            if (r->type == MEM_USABLE)
                last_class = USABLE;
            else if (r->type == MEM_BOOTLOADER_RECLAIMABLE)
                last_class = FIRMWARE;
            else if (r->type == MEM_KERNEL)
                last_class = DATA;
        }
        if (page == 0 || (last_class != NOT_RAM && !arch_address_mapped(address)))
            last_class = NOT_RAM;
    }
    if (last_class != DATA)
        return last_class;
    const uint8_t *p = (const uint8_t *)(uintptr_t)address;
    return p < __kernel_text_end ? TEXT :
           p >= font_psf_start && p < font_psf_end ? FONT :
           p < __data_start ? RODATA : DATA;
}

static uint8_t read_byte(uint64_t address)
{
    return *(const volatile uint8_t *)(uintptr_t)address;
}

/* ---------------- Adres ↔ ekran ---------------- */

static int row_bytes(void)    { return VW / view.zoom; }
static int window_bytes(void)
{
    return view.bits ? VW / STRIP_W * STRIP_H : row_bytes() * (VH / view.zoom);
}

/* Penceredeki n. baytın ekrandaki yeri ve boyutu. */
static void place(int n, int *x, int *y, int *w, int *h)
{
    if (view.bits) {
        *x = n / STRIP_H * STRIP_W;
        *y = TOP + n % STRIP_H * BIT_PX;
        *w = 8 * BIT_PX;
        *h = BIT_PX;
    } else {
        *x = n % row_bytes() * view.zoom;
        *y = TOP + n / row_bytes() * view.zoom;
        *w = *h = view.zoom;
    }
}

/* ---------------- Çizim ---------------- */

static uint32_t heated(uint32_t color, int h)
{
    return h ? ui_mix(color, 0xFFFFFF, 80 + h * 176 / HEAT_MAX) : color;
}

static void draw_bits(int x, int y, uint8_t value, int class, int h)
{
    uint32_t on = heated(classes[class].color, h), off = heated(0x101418, h / 3);
    for (int bit = 0; bit < 8; bit++)
        ui_rect(x + bit * BIT_PX, y, BIT_PX, BIT_PX, value & (0x80 >> bit) ? on : off);
}

/* Yeterince yaklaşınca baytın karşılığı olan harf de yazılır. */
static void draw_char(int x, int y, uint8_t value, int h)
{
    if (value > ' ' && value < 0x7F) {
        char s[2] = { (char)value, '\0' };
        ui_text(x + 4, y, 1, h > HEAT_MAX / 3 ? 0x000000 : 0xFFFFFF, s);
    }
}

/* Penceredeki belleği okuyup çizer. limit: açılıştaki tarama çizgisi için, yalnızca
 * bu y'nin üstü çizilir. Değişen bayt sayısını döndürür. */
static int draw_memory(int limit)
{
    int changed = 0, count = window_bytes(), columns = row_bytes();
    if (view.bits || view.zoom >= 8)        /* Karelerin arasındaki boşlukları temizle */
        ui_rect(0, TOP, VW, limit - TOP < VH ? limit - TOP : VH, 0x05070A);
    for (int n = 0; n < count; n++) {
        uint64_t address = view.base + (uint64_t)n;
        int class = classify(address);
        uint8_t value = class == NOT_RAM ? 0 : read_byte(address);

        if (view.fresh) {
            heat[n] = 0;
        } else if (value != previous[n]) {
            heat[n] = HEAT_MAX;
            changed++;
        } else if (heat[n]) {
            heat[n]--;
        }
        previous[n] = value;

        if (!view.bits && view.zoom == 1) {         /* En sık kullanılan yol: tek piksel */
            int y = TOP + n / columns;
            if (y < limit)
                demo_frame[y * DEMO_MAX_W + n % columns] = heated(colors[class][value], heat[n]);
            continue;
        }
        int x, y, w, h;
        place(n, &x, &y, &w, &h);
        if (y >= limit)
            continue;
        if (view.bits) {
            draw_bits(x, y, value, class, heat[n]);
        } else {
            int gap = view.zoom >= 8;               /* Büyük kareler arasında ince çizgi */
            ui_rect(x, y, w - gap, h - gap, heated(colors[class][value], heat[n]));
            if (view.zoom == MAX_ZOOM)
                draw_char(x, y, value, heat[n]);
        }
    }
    view.fresh = false;
    return changed;
}

/* RAM'in tamamı tek bir şerit; beyaz çizgi baktığımız yer. */
static void draw_ram_strip(int x, int y, int w, int h)
{
    for (int row = 0; row < h; row++) {
        int class = classify(ram_top / (uint64_t)h * (uint64_t)row + 4096);
        ui_rect(x, y + row, w, 1, ui_mix(0, classes[class].color, class == NOT_RAM ? 256 : 150));
    }
    int marker = y + (int)(view.base * (uint64_t)h / ram_top);
    ui_rect(x - 6, marker, w + 12, 2, 0xFFFFFF);
}

static void draw_panel(int changed)
{
    int x = VW + 16, y = TOP;
    int class = classify(view.cursor);
    ui_rect(VW, TOP, ui_w - VW, VH, 0x0A0D14);

    ui_text(x, y, 1, 0x7088B0, "İmlecin adresi");
    ui_textf(x, y + 18, 2, 0xFFFFFF, "0x%llx", (unsigned long long)view.cursor);
    ui_text(x, y + 56, 1, classes[class].color, classes[class].name);
    if (class != NOT_RAM) {
        uint8_t v = read_byte(view.cursor);
        char bin[9] = "00000000";
        for (int i = 0; i < 8; i++)
            bin[i] = v & (0x80 >> i) ? '1' : '0';
        ui_textf(x, y + 80, 2, 0xFFFFFF, "%02X", v);
        ui_textf(x + 48, y + 80, 1, 0xB0C4DE, "= %u", v);
        ui_textf(x + 48, y + 96, 1, 0xB0C4DE, "= %s", bin);
    }

    uint64_t offset;
    const char *name = class == TEXT ? ksym_lookup(view.cursor, &offset) : NULL;
    if (name) {
        ui_text(x, y + 124, 1, 0x7088B0, "Bu bayt şu fonksiyonda:");
        ui_textf(x, y + 142, 1, 0x40E0FF, "%.28s", name);
        ui_textf(x, y + 158, 1, 0x40E0FF, "+0x%llx", (unsigned long long)offset);
    } else if (view.cursor - (uintptr_t)typed < sizeof typed) {
        ui_text(x, y + 124, 1, 0x50FF90, "Yazdığın kelime burada!");
    }

    ui_textf(x, y + 190, 1, changed ? 0xFFFFFF : 0x7088B0, "Bu karede değişen: %d", changed);

    ui_textf(x, y + 222, 1, 0x7088B0, "RAM (%llu MiB)", (unsigned long long)(ram_top >> 20));
    draw_ram_strip(x + 6, y + 246, 34, VH - 256);
    for (int i = USABLE; i < CLASS_COUNT; i++) {
        ui_rect(x + 58, y + 250 + i * 24, 12, 12, classes[i].color);
        ui_textf(x + 76, y + 248 + i * 24, 1, 0xB0C4DE, "%s",
                 i == USABLE ? "Boş RAM" : i == FIRMWARE ? "Bellenim" : i == TEXT ? "Kod" :
                 i == RODATA ? "Sabitler" : i == FONT ? "Font" : "Değişkenler");
    }
}

static void draw_frame(int limit)
{
    ui_rect(0, 0, ui_w, TOP, 0x0A0D14);
    ui_rect(0, TOP + VH, ui_w, ui_h - TOP - VH, 0x0A0D14);
    int changed = draw_memory(limit);

    int x, y, w, h;
    uint64_t n = view.cursor - view.base;
    if (n < (uint64_t)window_bytes()) {
        place((int)n, &x, &y, &w, &h);
        ui_frame(x - 3, y - 3, w + 6, h + 6, 2, 0xFF4040);
    }

    ui_text(16, 14, 2, 0xFFFFFF, "RÖNTGEN");
    ui_textf(150, 12, 1, 0xB0C4DE, "%s   pencere 0x%llx - 0x%llx",
             view.bits ? "her nokta bir BİT" : "her kare bir BAYT",
             (unsigned long long)view.base,
             (unsigned long long)(view.base + (uint64_t)window_bytes()));
    ui_text(150, 32, 1, 0x7088B0, "Bu bir resim değil: işlemci bu baytları şu anda RAM'den okuyor.");

    y = TOP + VH + 14;
    ui_text(16, y, 1, 0xFFE640, "Bir kelime yaz: bellekte belirdiği yere uçarız.");
    ui_text(16, y + 22, 1, 0xB0C4DE,
            "Oklar: gez    + / -: yaklaş    Tab: sonraki durak    Enter: bayt/bit    Esc: çık");
    if (view.bits && classify(view.cursor) == FONT)
        ui_text(16, y + 44, 1, 0xFF8080,
                "Boşluk: imleçteki baytı ters çevir. O harf bilgisayarın HER YERİNDE değişir.");
    draw_panel(changed);
}

/* ---------------- Gezinme ---------------- */

/* Adresi pencerenin ortasına getirecek başlangıç adresi. */
static uint64_t base_for(uint64_t address)
{
    uint64_t half = (uint64_t)window_bytes() / 2, unit = (uint64_t)row_bytes();
    if (address < half + 16)
        return 0;
    if (!view.bits)
        return (address - half) / unit * unit;
    /* Bit görünümünde harfler 16 baytlık adımlarla dizilir: pencere bir harfin
     * başından başlasın, imleç de ortadaki sütunun ortasında olsun. */
    address -= (address - (uintptr_t)font_glyph_bitmap(0)) % 16;
    return address - VW / STRIP_W / 2 * STRIP_H - STRIP_H / 2;
}

/* Hedefe belleğin üzerinden uçar: aradaki adresler gerçekten gözümüzün önünden geçer. */
static void fly_to(uint64_t base, uint64_t cursor)
{
    const uint64_t length = arch_cycles_per_second() * 6 / 10;
    uint64_t from = view.base, start = arch_cycles(), t;
    uint64_t unit = view.bits ? 16 : (uint64_t)row_bytes();
    view.cursor = cursor;
    while (from != base && (t = (arch_cycles() - start) * 1024 / length) < 1024) {
        int64_t ease = (int64_t)(t * t * (3 * 1024 - 2 * t) >> 20);     /* 3t² - 2t³, 0-1024 */
        int64_t step = ((int64_t)(base - from) >> 10) * ease;
        view.base = from + (uint64_t)(step / (int64_t)unit * (int64_t)unit);
        view.fresh = true;
        draw_frame(ui_h);
        ui_present();
    }
    view.base = base;
    view.fresh = true;
}

static void set_view(bool bits, int zoom, uint64_t address)
{
    view.bits = bits;
    view.zoom = zoom;
    fly_to(base_for(address), address);
}

/* Tab ile gezilen duraklar */
static void visit(int stop)
{
    switch (stop) {
    case 0:     /* Çekirdeğin tamamına yakını */
        view.bits = false;
        view.zoom = 1;
        fly_to((uintptr_t)__kernel_start, (uintptr_t)draw_memory);
        break;
    case 1:     /* Font, bit görünümünde: 'A' harfinin ortası */
        set_view(true, 1, (uintptr_t)font_glyph_bitmap(font_glyph_index('A')) + 7);
        break;
    case 2:     /* Kendi değişkenlerimiz: her karede değişenler parlar */
        set_view(false, 8, (uintptr_t)&view);
        break;
    default:    /* Ayna: ekrana gönderdiğimiz resmin kendisi. Resim kendini gösterir. */
        set_view(false, 1, (uintptr_t)demo_frame + sizeof(uint32_t) * DEMO_MAX_W * 60);
        break;
    }
}
#define STOPS 4

static void move_cursor(int dx, int dy)
{
    int64_t step = view.bits ? 1 : view.zoom >= 8 ? 1 : 16 / view.zoom;
    int64_t delta = view.bits ? dx * (int64_t)STRIP_H + dy
                              : (dx + dy * (int64_t)row_bytes()) * step;
    int64_t next = (int64_t)view.cursor + delta;
    if (next < 0 || (uint64_t)next >= ram_top)
        return;
    view.cursor = (uint64_t)next;
    if (view.cursor < view.base || view.cursor >= view.base + (uint64_t)window_bytes()) {
        view.base = base_for(view.cursor);
        view.fresh = true;
    }
}

/* ---------------- Yazılan kelime ve font deneyi ---------------- */

static void log_typed(void)
{
    /* Test, aynı adresi QEMU'nun monitöründen (dışarıdan) okuyup karşılaştırır. */
    char line[128];
    ksnprintf(line, sizeof line, "Röntgen: 0x%llx adresinde \"%s\"",
              (unsigned long long)(uintptr_t)typed, typed);
    demo_serial_line(line);
}

static void type_text(const char *text)
{
    size_t used = strlen(typed);
    if (used + strlen(text) >= sizeof typed)
        used = 0;                           /* Doldu: baştan başla */
    strlcpy(typed + used, text, sizeof typed - used);
    log_typed();
}

static void erase_text(void)
{
    size_t n = strlen(typed);
    while (n > 0 && ((uint8_t)typed[--n] & 0xC0) == 0x80)
        typed[n] = '\0';                    /* UTF-8 devam baytlarını da sil */
    typed[n] = '\0';
}

/* Ters çevrilen font baytları; çıkarken geri alınır. */
static uint8_t *flipped[64];
static int flipped_count;

static void flip_font_byte(uint8_t *p)
{
    if (flipped_count == 64)
        return;
    *(volatile uint8_t *)p ^= 0xFF;
    flipped[flipped_count++] = p;
}

/* ---------------- Komut ---------------- */

static void open_view(const struct boot_info *bi)
{
    info = bi;
    ram_top = 0;
    for (uint64_t i = 0; i < bi->mem_region_count; i++) {
        const struct mem_region *r = &bi->mem_map[i];
        if (r->type == MEM_USABLE || r->type == MEM_KERNEL || r->type == MEM_BOOTLOADER_RECLAIMABLE)
            ram_top = r->base + r->length;  /* Harita adrese göre sıralı */
    }
    for (int c = 0; c < CLASS_COUNT; c++)
        for (int v = 0; v < 256; v++)       /* 0 bile zeminden ayrılsın: 28'den başla */
            colors[c][v] = ui_mix(0, classes[c].color, c == NOT_RAM ? 256 : 28 + v * 228 / 255);
    memset(typed, 0, sizeof typed);
    flipped_count = 0;
    view.bits = false;
    view.zoom = 1;
    view.base = (uintptr_t)__kernel_start;
    view.cursor = (uintptr_t)draw_memory;
    view.fresh = true;

    /* Açılış: tarama çizgisi yukarıdan aşağı iner, bellek arkasından belirir. */
    ui_clear(0);
    uint64_t start = arch_cycles(), length = arch_cycles_per_second();
    for (;;) {
        int y = TOP + (int)((arch_cycles() - start) * VH / length);
        if (y >= TOP + VH)
            break;
        draw_frame(y);
        ui_rect(0, y, VW, 3, 0xC0FFFF);
        ui_present();
    }
}

static void command_rontgen(const struct command_args *args)
{
    if (args->argc != 1) {
        kprintf("Kullanım: röntgen\n");
        return;
    }
    if (!ui_begin())
        return;
    kprintf("Röntgen açıldı.\n");
    open_view(args->bi);

    int stop = 0;
    for (bool running = true; running;) {
        keyboard_poll();
        struct key_event ev;
        while (running && keyboard_read_event(&ev)) {
            switch (ev.code) {
            case KEY_ESC:   running = false; break;
            case KEY_LEFT:  move_cursor(-1, 0); break;
            case KEY_RIGHT: move_cursor(1, 0); break;
            case KEY_UP:    move_cursor(0, -1); break;
            case KEY_DOWN:  move_cursor(0, 1); break;
            case KEY_TAB:   visit(stop = (stop + 1) % STOPS); break;
            case KEY_ENTER: set_view(!view.bits, view.zoom, view.cursor); break;
            case KEY_BACKSPACE: erase_text(); break;
            case KEY_CHAR: {
                char c = ev.text[0];
                if ((c == '+' || c == '-') && !view.bits) {
                    int zoom = c == '+' ? view.zoom * 2 : view.zoom / 2;
                    if (zoom >= 1 && zoom <= MAX_ZOOM) {
                        view.zoom = zoom;
                        view.base = base_for(view.cursor);
                        view.fresh = true;
                    }
                } else if (c == ' ' && view.bits && classify(view.cursor) == FONT) {
                    flip_font_byte((uint8_t *)(uintptr_t)view.cursor);
                } else if (c != '+' && c != '-') {
                    if (view.bits || view.zoom != MAX_ZOOM ||
                        view.cursor - (uintptr_t)typed >= sizeof typed)
                        set_view(false, MAX_ZOOM, (uintptr_t)typed);
                    draw_frame(ui_h);       /* Önce eski hâlini oku ki yeni harf parlasın */
                    type_text(ev.text);
                    view.cursor = (uintptr_t)typed + strlen(typed) - 1;
                }
                break;
            }
            default: break;
            }
        }
        draw_frame(ui_h);
        ui_present();
        arch_wait_for_interrupt();
    }

    while (flipped_count > 0)
        *(volatile uint8_t *)flipped[--flipped_count] ^= 0xFF;
    ui_end();
    kprintf("Röntgen kapatıldı.\n");
}

SHELL_COMMAND(rontgen, "röntgen", command_rontgen, "RAM'i canlı görüntü olarak gösterir (Esc ile döner).");
