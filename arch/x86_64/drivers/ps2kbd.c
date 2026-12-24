/*
 * ps2kbd.c — PS/2 klavye denetleyicisinden (8042) kesme (IRQ1) ile tuş kodu okuma.
 *
 * 8042 denetleyicisi iki I/O portu kullanır:
 *   0x60  veri portu  : tuş kodu buradan okunur, cihaza gidecek bayt buraya yazılır
 *   0x64  durum portu : okununca durum baytı gelir, yazılınca denetleyiciye komut gider
 *
 * Durum baytındaki bitler:
 *   bit 0 (OBF) = 1 : veri portunda okunmayı bekleyen bir bayt var
 *   bit 1 (IBF) = 1 : denetleyici henüz önceki yazdığımızı almadı, yazma, bekle
 *   bit 5 (AUX) = 1 : bekleyen bayt klavyeden değil fareden geldi
 *
 * Tuşa basılınca denetleyici IRQ1'i kaldırır; işlemci uyuyorsa uyanır ve
 * kbd_interrupt baytı okuyup kuyruğa koyar. Ana döngünün porta bakması gerekmez.
 * Kesmeler açılamadıysa (PIT'i çalışmayan bilgisayar, pit.c) eski yöntem olan
 * "yoklama" sürer: ana döngü arch_kbd_poll ile durum portuna bakar.
 *
 * Gelen kodlar "scancode set 1": tuşa basınca bir kod (make), bırakınca aynı
 * kodun 7. biti 1 yapılmış hâli (break = make | 0x80). Örnek: A tuşu 0x1E / 0x9E.
 * Ok tuşları, sağ Ctrl, AltGr gibi bazı tuşlar önce 0xE0 ön ekini gönderir.
 */
#include <stdbool.h>
#include <stdint.h>
#include "arch.h"
#include "keyboard.h"
#include "x86_64.h"

#define PS2_DATA        0x60
#define PS2_STATUS      0x64    /* Okurken durum portu */
#define PS2_COMMAND     0x64    /* Yazarken komut portu (aynı adres) */

#define PS2_STATUS_OBF  0x01    /* Okunacak bayt var */
#define PS2_STATUS_IBF  0x02    /* Denetleyici meşgul, yazma */
#define PS2_STATUS_AUX  0x20    /* Bayt fareden geldi */

/* Denetleyici komutları (0x64'e yazılır) */
#define CMD_READ_CONFIG   0x20  /* Yapılandırma baytını oku (cevap 0x60'tan gelir) */
#define CMD_WRITE_CONFIG  0x60  /* Sonraki 0x60 yazımı yapılandırma baytı olur */
#define CMD_ENABLE_PORT1  0xAE  /* Klavye portunu aç */

/* Yapılandırma baytındaki bitler */
#define CFG_PORT1_IRQ     0x01  /* Klavye IRQ1 üretsin mi */
#define CFG_PORT1_CLK_OFF 0x10  /* 1 ise klavye saati kapalı, yani klavye susar */
#define CFG_TRANSLATE     0x40  /* Klavyenin kodlarını set 1'e çevir */

/* Klavyenin kendisine giden komut (0x60'a yazılır) */
#define KBD_ENABLE_SCAN   0xF4  /* Tuş göndermeye başla, cevap 0xFA (ACK) */

/* Bekleme döngülerinin üst sınırı. Gerçek donanımda her inb yaklaşık 1 mikrosaniye,
 * yani bu ~0,1 saniye eder. Denetleyici hiç cevap vermezse sonsuza kadar dönmeyelim. */
#define PS2_TIMEOUT 100000

#define IRQ_KEYBOARD 1

static bool use_irq;            /* true: baytları kesme getiriyor, yoklama kapalı */

/* Denetleyici yazmaya hazır olana kadar bekle (IBF = 0). */
static bool wait_can_write(void)
{
    for (int i = 0; i < PS2_TIMEOUT; i++)
        if (!(inb(PS2_STATUS) & PS2_STATUS_IBF))
            return true;
    return false;
}

/* Okunacak bir bayt gelene kadar bekle (OBF = 1). */
static bool wait_can_read(void)
{
    for (int i = 0; i < PS2_TIMEOUT; i++)
        if (inb(PS2_STATUS) & PS2_STATUS_OBF)
            return true;
    return false;
}

/* Bekleyen ne varsa okuyup at. */
static void flush(void)
{
    for (int i = 0; i < 64 && (inb(PS2_STATUS) & PS2_STATUS_OBF); i++)
        (void)inb(PS2_DATA);
}

/* Denetleyicide bir bayt varsa okur. Klavyeden geldiyse *scancode'a yazar. */
static bool read_byte(uint8_t *scancode)
{
    uint8_t status = inb(PS2_STATUS);
    if (!(status & PS2_STATUS_OBF))
        return false;               /* Bekleyen bayt yok */

    uint8_t data = inb(PS2_DATA);   /* Okumak tamponu boşaltır */
    if (status & PS2_STATUS_AUX)
        return false;               /* Fare verisi: şimdilik yok say */

    *scancode = data;
    return true;
}

/* IRQ1: tuşa basıldı ya da bırakıldı. Baytı kuyruğa koyup hemen döner; hangi harf
 * olduğunu kesme bittikten sonra keyboard_read_event çözer. */
static void kbd_interrupt(void)
{
    uint8_t scancode;
    if (read_byte(&scancode))
        keyboard_push_scancode(scancode);
}

bool arch_kbd_init(void)
{
    /* Ayar sırasındaki cevap baytlarını (0xFA gibi) kesme kapıp tuş sanmasın. */
    irq_mask(IRQ_KEYBOARD);
    use_irq = interrupts_enabled();

    /* 1) Firmware'den kalmış, okunmamış baytları temizle. */
    flush();

    /* 2) Yapılandırma baytını oku. */
    if (!wait_can_write()) return false;
    outb(PS2_COMMAND, CMD_READ_CONFIG);
    if (!wait_can_read()) return false;
    uint8_t cfg = inb(PS2_DATA);

    /* 3) Firmware'in nasıl bıraktığına güvenmeden istediğimiz gibi ayarla:
     *    - çeviri açık: kodlar her zaman set 1 gelsin
     *    - klavye saati açık: klavye konuşabilsin
     *    - IRQ1 açık: her bayt için kesme gelsin (yoklamadaysak kapalı) */
    cfg |= CFG_TRANSLATE;
    cfg &= (uint8_t)~(CFG_PORT1_IRQ | CFG_PORT1_CLK_OFF);
    if (use_irq)
        cfg |= CFG_PORT1_IRQ;
    if (!wait_can_write()) return false;
    outb(PS2_COMMAND, CMD_WRITE_CONFIG);
    if (!wait_can_write()) return false;
    outb(PS2_DATA, cfg);

    /* 4) Klavye portunu aç. */
    if (!wait_can_write()) return false;
    outb(PS2_COMMAND, CMD_ENABLE_PORT1);

    /* 5) Klavyeye "tuş göndermeye başla" de ve cevabını (0xFA) bekle. */
    if (!wait_can_write()) return false;
    outb(PS2_DATA, KBD_ENABLE_SCAN);
    if (wait_can_read())
        (void)inb(PS2_DATA);    /* ACK'i oku; tuş kodu sanılmasın */

    flush();
    if (use_irq) {
        irq_register(IRQ_KEYBOARD, kbd_interrupt);
        irq_unmask(IRQ_KEYBOARD);
    }
    return true;
}

bool arch_kbd_poll(uint8_t *scancode)
{
    if (use_irq)
        return false;               /* Baytlar kesmeyle geliyor, porta dokunma */
    return read_byte(scancode);
}

/* ---------------- Yeniden başlatma ----------------
 *
 * 8042 denetleyicisinin bir çıkışı, tarihsel olarak işlemcinin RESET
 * hattına bağlıdır (IBM PC/AT'den kalma). 0xFE komutu bu hattı kısa bir
 * süre aşağı çeker ve makine yeniden başlar. QEMU ve çoğu PC bunu destekler.
 */
#define CMD_PULSE_RESET 0xFE

_Noreturn void arch_reboot(void)
{
    __asm__ volatile ("cli");

    if (wait_can_write())
        outb(PS2_COMMAND, CMD_PULSE_RESET);

    /* Reset hattının devreye girmesi için kısa bir süre tanı. */
    for (int i = 0; i < PS2_TIMEOUT; i++)
        (void)inb(PS2_STATUS);

    /* Yedek yol: "üçlü hata" (triple fault). Boş bir IDT yükleyip istisna
     * üretiriz: işlemci istisna için işleyici bulamaz, çift hata işleyicisini
     * de bulamaz ve kendini sıfırlar. */
    struct __attribute__((packed)) { uint16_t limit; uint64_t base; } empty_idt = { 0, 0 };
    __asm__ volatile ("lidt %0; int3" : : "m"(empty_idt));

    arch_halt();    /* Buraya gelinmemeli */
}
