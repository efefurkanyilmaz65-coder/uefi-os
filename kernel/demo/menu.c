/*
 * menu.c — Bütün gösterimleri tek ekranda toplayan menü (menü komutu).
 *
 * Menü yeni bir şey çalıştırmaz: seçilen satırdaki komutu, klavyeden yazılmış gibi
 * shell_dispatch'e verir. Komut satırında henüz olmayan komutlar listede görünmez;
 * eklendikleri anda kendiliğinden çıkarlar.
 */
#include "arch.h"
#include "demo_text.h"
#include "fbcon.h"
#include "font.h"
#include "keyboard.h"
#include "kprintf.h"
#include "shell.h"
#include "string.h"
#include "timer.h"
#include "ui.h"

#define COLUMNS   5
#define ROWS      5
#define BACKDROP  0x0A0F18u
#define PANEL     0x121A27u
#define DIM       0x7F8DA3u
#define BRIGHT    0xF2F6FCu

struct item {
    const char *title;
    const char *command;    /* Komut satırına yazılacak metin */
    const char *what;       /* Ekranda ne olacak */
    const char *hardware;   /* Hangi donanıma dokunuyor */
    bool text;              /* Yazı basıp hemen biten komut: sonucu okunsun diye beklenir */
};

static const struct column {
    const char *title;
    uint32_t color;
    uint8_t icon[8];        /* 8x8 resim, her bayt bir satır */
    struct item items[ROWS];
} columns[COLUMNS] = {
    { "İŞLEMCİ", 0xFF6B6B, { 0x24, 0x7E, 0xC3, 0x5A, 0x5A, 0xC3, 0x7E, 0x24 }, {
        { "Hapishane", "hapishane", "Rastgele baytlar program diye çalışır, çekirdek ayakta kalır.",
          "Kullanıcı kipi (halka 3), sayfa izinleri, zamanlayıcı kesmesi", false },
        { "Çekirdekler", "çekirdekler", "Uyuyan işlemci çekirdekleri uyanır, bir fraktalı birlikte çizer.",
          "ACPI tablosu, yerel APIC, INIT ve SIPI kesmeleri", false },
        { "Ağır çekim", "ağırçekim", "İşlemci her komuttan sonra durur; register'lar canlı görünür.",
          "RFLAGS'taki TF biti ve #DB istisnası", false },
        { "Ölümsüz", "ölümsüz", "Çekirdek bilerek çökertilir, her seferinde kaldığı yerden döner.",
          "İşlemci istisnaları: #DE, #PF, #UD, #GP", false },
        { "Derle", "derle", "Yazdığın formül makine koduna çevrilir ve ekranı boyar.",
          "Bellekte üretilen x86-64 komutları", false },
    } },
    { "BELLEK", 0x4FC3F7, { 0x00, 0xFF, 0x81, 0xBD, 0xBD, 0x81, 0xFF, 0xAA }, {
        { "Röntgen", "röntgen", "RAM canlı bir görüntüye dönüşür; yazdığın kelime içinde belirir.",
          "Bellek haritası ve RAM'in kendisi", false },
        { "Anı kaydet", "zaman kaydet", "Çekirdeğin şu anki hâlini belleğe kaydeder.",
          "Çekirdeğin değişkenleri, yığını ve register'ları", true },
        { "Geçmişe dön", "zaman", "Kayıtlı anlar arasında gezip birine dönersin. Önce bir an kaydet.",
          "Kaydedilen bellek kopyası geri yazılır", false },
        { "Yağmur", "yağmur", "Çalışan çekirdeğin gerçek makine kodu ekrana yağar.",
          "Çekirdeğin .text bölümü", false },
        { "Hayalet", "hayalet", "Yeniden başlatmadan sağ çıkan notu okur.",
          "Yeniden başlatmada silinmeyen RAM", true },
    } },
    { "DONANIM", 0x81E979, { 0x24, 0x24, 0x7E, 0x7E, 0x7E, 0x3C, 0x18, 0x18 }, {
        { "Yolculuk", "yolculuk", "Bir tuşun klavyeden ekrandaki piksele kadar bütün yolu.",
          "PS/2 klavye denetleyicisi (port 0x60) ve font", false },
        { "Saat", "saat", "Bilgisayar kapalıyken de sayan çipten okunan canlı saat.",
          "CMOS gerçek zaman saati (port 0x70, 0x71)", false },
        { "Tarih", "tarih", "Aynı çipten tarih ve saati tek satırda yazar.",
          "CMOS gerçek zaman saati (port 0x70, 0x71)", true },
        { "Kesmeler", "kesmeler", "Aygıtların işlemciyi kaç kez uyandırdığını sayar.",
          "PIC, zamanlayıcı (IRQ 0) ve klavye (IRQ 1)", true },
    } },
    { "MÜZİK VE OYUN", 0xFFD166, { 0x0F, 0x09, 0x09, 0x08, 0x38, 0x78, 0x70, 0x00 }, {
        { "Konuş", "konuş", "Bilgisayar kendini sesli tanıtır, ekrandaki yüz konuşur.",
          "AC'97 ses kartı: PCI ve DMA", false },
        { "Piyano", "piyano", "Klavye piyanoya dönüşür, ses PC hoparlöründen çıkar.",
          "PIT kanal 2 ve hoparlör (port 0x42, 0x61)", false },
        { "Böcek Avı", "oyun", "Devre kartında böcek avı. WASD ile yürü, oklarla ateş et.",
          "Ham tuş kodları, işlemci sayacı (TSC) ve hoparlör", false },
        { "Kar tanesi", "kar", "Üç boyutlu kar tanesi, ekran kartı hızlandırması olmadan döner.",
          "Framebuffer: her pikseli işlemci hesaplar", false },
        { "Gizli yazı", "gizliyazı UEFI", "Sesin içine yazı saklar, telefondaki spektrogram gösterir.",
          "PIT kanal 2 ve hoparlör (port 0x42, 0x61)", false },
    } },
    { "SİSTEM", 0xC792EA, { 0x18, 0x5A, 0x3C, 0xE7, 0xE7, 0x3C, 0x5A, 0x18 }, {
        { "Bellek", "mem", "Ne kadar RAM'in boş olduğunu yazar.", "UEFI'den alınan bellek haritası", true },
        { "Süre", "uptime", "Sistemin ne kadar süredir açık olduğunu yazar.", "PIT zamanlayıcı, saniyede 100 kesme", true },
        { "Komutlar", "help", "Komut satırında yazılabilecek her şeyi listeler.", "Komut tablosu", true },
        { "Hakkında", "about", "Proje hakkında kısa bilgi.", "Sıfırdan yazılan 64 bit çekirdek", true },
    } },
};

/* Komutun ilk sözcüğü (adı) komut satırında var mı? */
static bool available(const struct item *item)
{
    if (!item->command)
        return false;
    char name[32];
    strlcpy(name, item->command, sizeof name);
    for (char *p = name; *p; p++)
        if (*p == ' ')
            *p = '\0';
    return shell_find(name) != NULL;
}

/* Sütunda görünen satırları list'e yazar, sayısını döndürür. */
static int visible(int column, const struct item *list[ROWS])
{
    int count = 0;
    for (int i = 0; i < ROWS; i++)
        if (available(&columns[column].items[i]))
            list[count++] = &columns[column].items[i];
    return count;
}

static void draw_icon(int x, int y, int scale, const uint8_t icon[8], uint32_t color)
{
    for (int row = 0; row < 8; row++)
        for (int col = 0; col < 8; col++)
            if (icon[row] & (0x80 >> col))
                ui_rect(x + col * scale, y + row * scale, scale, scale, color);
}

/* glow: seçili satırın parlaklığı, 0-256 */
static void draw(int column, int row, int glow)
{
    const int margin = 24, gap = 12, top = 116, item_h = 62;
    const int width = (ui_w - 2 * margin - (COLUMNS - 1) * gap) / COLUMNS;
    const int column_h = 48 + ROWS * item_h + 6;
    const struct item *list[ROWS], *chosen = NULL;

    ui_clear(BACKDROP);
    ui_text(margin, 24, 4, BRIGHT, "UEFI OS");
    ui_text(margin + 8 * 4 * (int)font_width(), 32, 1, DIM, "Sıfırdan yazıldı: altında Windows ya da Linux yok.");
    ui_text(margin + 8 * 4 * (int)font_width(), 54, 1, DIM, "Burada açılan her şey kendi çekirdeğimizin içinde çalışır.");
    struct arch_datetime now;
    if (arch_rtc_read(&now)) {
        char clock[16];
        ksnprintf(clock, sizeof clock, "%02u:%02u:%02u", (unsigned)now.hour,
                  (unsigned)now.minute, (unsigned)now.second);
        ui_text(ui_w - margin - ui_text_width(2, clock), 32, 2, BRIGHT, clock);
    }

    for (int c = 0; c < COLUMNS; c++) {
        const struct column *col = &columns[c];
        int x = margin + c * (width + gap), count = visible(c, list);
        bool active = c == column;
        ui_rect(x, top, width, column_h, PANEL);
        ui_rect(x, top, width, 3, active ? col->color : ui_mix(PANEL, col->color, 110));
        draw_icon(x + 12, top + 15, 2, col->icon, col->color);
        ui_text(x + 38, top + 15, 1, col->color, col->title);

        for (int i = 0; i < count; i++) {
            int y = top + 48 + i * item_h;
            bool selected = active && i == row;
            if (selected) {
                chosen = list[i];
                ui_rect(x + 6, y, width - 12, item_h - 6, ui_mix(PANEL, col->color, 50 + glow / 6));
                ui_frame(x + 6, y, width - 12, item_h - 6, 2, ui_mix(PANEL, col->color, 128 + glow / 2));
            }
            int scale = ui_text_width(2, list[i]->title) <= width - 32 ? 2 : 1;
            ui_text(x + 16, y + (scale == 2 ? 4 : 12), scale,
                    selected ? BRIGHT : 0xC4CEDDu, list[i]->title);
            ui_text(x + 16, y + 37, 1, selected ? BRIGHT : DIM, list[i]->command);
        }
    }

    int y = top + column_h + 16;
    if (chosen) {
        uint32_t color = columns[column].color;
        ui_rect(margin, y, ui_w - 2 * margin, 104, PANEL);
        ui_rect(margin, y, 4, 104, color);
        ui_text(margin + 20, y + 12, 2, color, chosen->title);
        ui_text(margin + 20, y + 52, 1, BRIGHT, chosen->what);
        int x = ui_text(margin + 20, y + 76, 1, DIM, "Dokunduğu yer: ");
        ui_text(x, y + 76, 1, 0xC4CEDDu, chosen->hardware);
    }
    ui_text(margin, ui_h - 28, 1, DIM, "Oklar: gez    Enter: aç    Esc: komut satırı");
    ui_present();
}

static void wait_any_key(void)
{
    struct key_event ev;
    kprintf(ANSI_CYAN "\nMenüye dönmek için bir tuşa basın." ANSI_RESET "\n");
    for (;;) {
        keyboard_poll();
        if (keyboard_read_event(&ev))
            return;
        arch_wait_for_interrupt();
    }
}

/* Satırdaki komutu, klavyeden yazılmış gibi çalıştırır. */
static void run(const struct boot_info *bi, const struct item *item)
{
    char line[48], *argv[4];
    int argc = 0;
    strlcpy(line, item->command, sizeof line);
    argv[argc++] = line;
    for (char *p = line; *p; p++) {
        if (*p == ' ' && argc < 3) {
            *p = '\0';
            argv[argc++] = p + 1;
        }
    }
    argv[argc] = NULL;

    ui_end();       /* Yazı konsoluna dön: komut kendi ekranını kendisi açar */
    kprintf("\n> %s\n", item->command);
    uint64_t start = arch_cycles();
    shell_dispatch(bi, argc, argv);
    /* Hemen biten bir gösterim açılamamış demektir (ör. "Henüz kayıt yok");
     * nedenini yazan satır okunmadan menü üstüne çizilmesin. */
    if (item->text || arch_cycles() - start < arch_cycles_per_second() / 2)
        wait_any_key();
}

static void command_menu(const struct command_args *args)
{
    static int column, row;     /* Menü yeniden açılınca kaldığı yerden devam etsin */
    if (args->argc != 1) {
        kprintf("Kullanım: menü\n");
        return;
    }
    if (!ui_begin())
        return;
    kprintf("Menü açıldı. Esc ile çıkılır.\n");

    uint64_t frame_cycles = arch_cycles_per_second() / 25, next = 0;
    int phase = 0;
    for (;;) {
        const struct item *list[ROWS];
        int count = visible(column, list);
        if (row >= count)
            row = count - 1;

        struct key_event ev;
        keyboard_poll();
        while (keyboard_read_event(&ev)) {
            next = 0;
            if (ev.code == KEY_ESC) {
                ui_end();
                kprintf("Menü kapatıldı.\n");
                return;
            } else if (ev.code == KEY_LEFT || ev.code == KEY_RIGHT) {
                column = (column + (ev.code == KEY_RIGHT ? 1 : COLUMNS - 1)) % COLUMNS;
                count = visible(column, list);
                if (row >= count)
                    row = count - 1;
            } else if (ev.code == KEY_DOWN) {
                row = (row + 1) % count;
            } else if (ev.code == KEY_UP) {
                row = (row + count - 1) % count;
            } else if (ev.code == KEY_ENTER) {
                run(args->bi, list[row]);
                if (!ui_begin())
                    return;
                demo_serial_line("Menüye dönüldü.");
                break;
            }
        }

        if (arch_cycles() >= next) {
            next = arch_cycles() + frame_cycles;
            phase = (phase + 12) & 511;
            draw(column, row, phase < 256 ? phase : 511 - phase);
        }
        arch_wait_for_interrupt();
    }
}

SHELL_COMMAND(menu, "menü", command_menu, "Bütün gösterimleri, müziği ve oyunu tek ekranda toplar.");
SHELL_COMMAND(menu_ascii, "menu", command_menu, "menü ile aynı.");
