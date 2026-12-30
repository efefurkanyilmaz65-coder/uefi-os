/*
 * konus.c — "konuş" komutu: bilgisayar kendini sesli tanıtır.
 *
 * ses/konus.wav derlenirken çekirdeğe gömülür (dosya sistemi yok). Kayıt 48 kHz'e
 * çevrilip parça parça ses kartına verilir. Ağız ve altyazı, kartın "şu ana kadar
 * çaldığım örnek" sayısına bakılarak çizilir; bu yüzden sesle birlikte ilerler.
 *
 * Kaydı değiştirmek için ses/konus.wav'ın üzerine yazmak yeter (docs/DEMO_KONUS.md).
 */
#include "arch.h"
#include "demo.h"
#include "demo_text.h"
#include "keyboard.h"
#include "kprintf.h"
#include "shell.h"
#include "string.h"
#include "timer.h"
#include "ui.h"

__asm__(
    ".section .rodata\n"
    ".balign 4\n"
    "talk_wav:      .incbin \"ses/konus.wav\"\n"
    "talk_wav_end:\n"
    "talk_text:     .incbin \"ses/konus.txt\"\n"
    "talk_text_end:\n"
    ".previous\n");
extern const uint8_t talk_wav[], talk_wav_end[];
extern const char talk_text[], talk_text_end[];

#define BACK  0x070B12u
#define GLOW  0x4FE3FFu
#define DIM   0x7F8DA3u

static struct {
    const uint8_t *samples;
    uint32_t count, rate, channels;
} voice;

static uint32_t read_le(const uint8_t *p, int bytes)
{
    uint32_t v = 0;
    while (bytes-- > 0)
        v = v << 8 | p[bytes];
    return v;
}

/* WAV: "RIFF", sonra adı ve uzunluğu yazılı parçalar. fmt biçimi, data örnekleri taşır. */
static bool parse_wav(void)
{
    const uint8_t *p = talk_wav, *end = talk_wav_end;
    memset(&voice, 0, sizeof voice);
    if (end - p < 12 || memcmp(p, "RIFF", 4) != 0 || memcmp(p + 8, "WAVE", 4) != 0)
        return false;
    for (p += 12; end - p >= 8;) {
        uint32_t size = read_le(p + 4, 4);
        const uint8_t *body = p + 8;
        if (size > (uint32_t)(end - body))
            size = (uint32_t)(end - body);
        if (memcmp(p, "fmt ", 4) == 0 && size >= 16) {
            voice.channels = read_le(body + 2, 2);
            voice.rate = read_le(body + 4, 4);
            if (read_le(body + 14, 2) != 16)
                return false;
        } else if (memcmp(p, "data", 4) == 0) {
            if (voice.channels < 1 || voice.channels > 2 || voice.rate < 8000 || voice.rate > 96000)
                return false;
            voice.samples = body;
            voice.count = size / (2 * voice.channels);
            return voice.count > 0;
        }
        if (size + (size & 1) >= (uint32_t)(end - body))
            return false;
        p = body + size + (size & 1);
    }
    return false;
}

static int source(uint64_t n)
{
    if (n >= voice.count)
        return 0;
    return (int16_t)read_le(voice.samples + n * 2 * voice.channels, 2);
}

/* 48 kHz'lik n. örnek: kayıttaki iki komşu örneğin arasından, uzaklığa göre. */
static int resampled(uint64_t n)
{
    uint64_t at = n * voice.rate * 256 / ARCH_SOUND_RATE;
    int t = (int)(at & 255);
    return (source(at >> 8) * (256 - t) + source((at >> 8) + 1) * t) / 256;
}

/* Altyazı satırı: "başladığı_ms metin". Şu an geçerli olanı out'a kopyalar. */
static void caption_at(uint64_t ms, char *out, size_t size)
{
    out[0] = '\0';
    for (const char *p = talk_text; p < talk_text_end;) {
        uint64_t start = 0;
        while (p < talk_text_end && *p >= '0' && *p <= '9')
            start = start * 10 + (uint64_t)(*p++ - '0');
        if (p < talk_text_end && *p == ' ')
            p++;
        const char *text = p;
        while (p < talk_text_end && *p != '\n' && *p != '\r')
            p++;
        size_t length = (size_t)(p - text);
        if (length > 0 && start <= ms) {
            if (length >= size)
                length = size - 1;
            memcpy(out, text, length);
            out[length] = '\0';
        }
        while (p < talk_text_end && (*p == '\n' || *p == '\r'))
            p++;
    }
}

static void ellipse(int cx, int cy, int rx, int ry, uint32_t color)
{
    int half = 0;
    for (int y = -ry; y <= ry; y++) {
        int64_t room = (int64_t)rx * rx * (ry * ry - y * y);
        while ((int64_t)(half + 1) * (half + 1) * ry * ry <= room)
            half++;
        while (half > 0 && (int64_t)half * half * ry * ry > room)
            half--;
        ui_rect(cx - half, cy + y, 2 * half + 1, 1, color);
    }
}

/* Gözler 4 saniyede bir kırpılır; konuşurken ses yükseldikçe biraz büyür. */
static void draw_eyes(int cy, uint64_t ms, int loud)
{
    int phase = (int)(ms % 4000), open = 84 + loud / 10;
    if (phase < 200)
        open = open * (phase < 100 ? 100 - phase : phase - 100) / 100;
    if (open < 4)
        open = 4;
    for (int side = -1; side <= 1; side += 2) {
        int cx = ui_w / 2 + side * 190;
        ellipse(cx, cy, 72, open + 8, ui_mix(BACK, GLOW, 60));
        ellipse(cx, cy, 62, open, GLOW);
        if (open > 40)
            ellipse(cx + 20, cy - open / 3, 14, 18, 0xFFFFFF);
    }
}

#define BARS 41
/* Ağız: kayıtta şu an çalınan yerin çevresi. Döndürdüğü: o anki ses düzeyi, 0-255. */
static int measure(uint64_t position, bool talking, int height[BARS])
{
    int loudest = 0;
    for (int b = 0; b < BARS; b++) {
        int peak = 0;
        for (int k = 0; talking && k < 24; k++) {       /* Çubuk başına ~2 ms */
            int64_t n = (int64_t)position + (b - BARS / 2) * 96 + k * 4;
            int v = n < 0 ? 0 : resampled((uint64_t)n);
            v = v < 0 ? -v : v;
            if (v > peak)
                peak = v;
        }
        if (peak > loudest)
            loudest = peak;
        int far = b - BARS / 2;                         /* Kenarlara doğru incelir */
        height[b] = peak * 110 / 32768 * (22 * 22 - far * far) / (22 * 22);
    }
    return loudest * 255 / 32768;
}

static void draw_frame(uint64_t position, bool talking, uint64_t ms, const char *hardware)
{
    int height[BARS], loud = measure(position, talking, height);
    ui_clear(BACK);
    ui_text(24, 20, 2, 0xFFFFFF, "UEFI OS");
    draw_eyes(ui_h / 2 - 150, ms, loud);

    int mouth = ui_h / 2 + 70;
    for (int b = 0; b < BARS; b++) {
        int x = ui_w / 2 + (b - BARS / 2) * 12 - 4, h = height[b] + 3;
        ui_rect(x, mouth - h, 8, 2 * h, ui_mix(GLOW, 0xFFFFFF, height[b] * 2));
    }

    char caption[160];
    caption_at(position * 1000 / ARCH_SOUND_RATE, caption, sizeof caption);
    if (talking && caption[0]) {
        int scale = 3;
        while (scale > 1 && ui_text_width(scale, caption) > ui_w - 80)
            scale--;
        ui_text_center(ui_h - 180, scale, 0xFFFFFF, caption);
    }
    ui_text(24, ui_h - 56, 1, DIM, hardware);
    ui_text(24, ui_h - 32, 1, DIM, "Enter: yeniden konuş    Esc: çık");
    ui_present();
}

/* Kuyrukta yer oldukça kaydın devamını karta verir. */
static void feed(uint64_t *written, uint64_t total)
{
    static int16_t block[ARCH_SOUND_BLOCK];
    while (*written < total && arch_sound_space() > 0) {
        for (int i = 0; i < ARCH_SOUND_BLOCK; i++)
            block[i] = (int16_t)resampled(*written + (uint64_t)i);
        arch_sound_write(block);
        *written += ARCH_SOUND_BLOCK;
    }
}

void talk_demo(void)
{
    if (!parse_wav()) {
        kprintf("ses/konus.wav okunamadı: 16 bit PCM WAV olmalı.\n");
        return;
    }
    if (!ui_begin())
        return;

    struct arch_sound_info card;
    char hardware[160], line[96];
    uint64_t total = (uint64_t)voice.count * ARCH_SOUND_RATE / voice.rate;
    uint64_t begin = arch_cycles(), per_ms = arch_cycles_per_second() / 1000;
    bool again = true, quit = false;

    while (again && !quit) {
        again = false;
        bool sound = arch_sound_open(&card);
        if (sound)
            ksnprintf(hardware, sizeof hardware,
                      "Ses kartı: AC'97 (PCI %02x:%02x, kimlik %04x:%04x, port 0x%x). Sürücüsü bu çekirdeğin içinde.",
                      card.bus, card.slot, card.vendor, card.device, card.dma_port);
        else
            strlcpy(hardware, "Tanıdığım bir ses kartı yok, sessiz konuşuyorum.", sizeof hardware);
        ksnprintf(line, sizeof line, "Konuş: %s, %llu ms", sound ? "ses kartı bulundu" : "ses kartı yok",
                  (unsigned long long)(total * 1000 / ARCH_SOUND_RATE));
        demo_serial_line(line);

        uint64_t written = 0, position = 0, start = arch_cycles();
        bool talking = true;
        while (!again && !quit) {
            if (talking) {
                uint64_t now = (arch_cycles() - start) / per_ms * (ARCH_SOUND_RATE / 1000);
                if (sound) {
                    feed(&written, total);
                    now = arch_sound_position();
                }
                if (now > position)         /* Blok geçişinde bir an geri okunabilir */
                    position = now;
                if (position >= total) {
                    talking = false;
                    if (sound)
                        arch_sound_close();
                    ksnprintf(line, sizeof line, "Konuş: kayıt bitti, %llu ms sürdü",
                              (unsigned long long)((arch_cycles() - start) / per_ms));
                    demo_serial_line(line);
                }
            }
            draw_frame(position, talking, (arch_cycles() - begin) / per_ms, hardware);

            struct key_event ev;
            keyboard_poll();
            while (keyboard_read_event(&ev)) {
                quit = quit || ev.code == KEY_ESC;
                again = again || ev.code == KEY_ENTER;
            }
            arch_wait_for_interrupt();
        }
        if (talking && sound)
            arch_sound_close();
    }
    ui_end();
    kprintf("Konuşma kapatıldı.\n");
}

static void command_talk(const struct command_args *args)
{
    if (args->argc != 1) {
        kprintf("Kullanım: konuş\n");
        return;
    }
    talk_demo();
}

SHELL_COMMAND(konus, "konuş", command_talk, "Bilgisayar kendini sesli tanıtır (Esc ile döner).");
