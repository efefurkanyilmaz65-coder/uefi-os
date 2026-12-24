/*
 * tsc.c — İşlemcinin zaman damgası sayacı (TSC) ve saniyedeki adım sayısı.
 *
 * TSC, işlemci açıldığından beri sabit hızla artan 64 bitlik bir sayaçtır; rdtsc
 * komutuyla okunur. Ne kadar hızlı arttığı işlemciden işlemciye değişir. Bunu
 * öğrenmek için sayacı bilinen bir süre boyunca izleriz: PIT'in 2. kanalını
 * (PC hoparlörünü süren kanal) 10 ms'lik tek atımlık sayıma kurup bitmesini
 * yoklamayla bekleriz. Kesme gerekmez, 0. kanala (E5'in 100 Hz zamanlayıcısı)
 * dokunulmaz.
 *
 * Kaynak: OSDev Wiki "Programmable Interval Timer" (kanal 2, port 0x61) ve
 * Intel SDM Vol. 3B, 18.17 "Time-Stamp Counter".
 */
#include <stdint.h>
#include "arch.h"
#include "x86_64.h"

#define PIT_HZ          1193182u    /* PIT giriş saati (Hz) */
#define PIT_CH2_DATA    0x42
#define PIT_COMMAND     0x43
#define PIT_CH2_ONESHOT 0xB0        /* Kanal 2, düşük+yüksek bayt, mod 0, ikili */
#define PORT_B          0x61        /* "System control port B" */
#define PORT_B_GATE2    0x01        /* Kanal 2 sayımı açık */
#define PORT_B_SPEAKER  0x02        /* Hoparlöre bağlı: kapalı tutuyoruz */
#define PORT_B_OUT2     0x20        /* Kanal 2 çıkışı: sayım bitince 1 olur */

#define CALIBRATE_MS    10
#define CALIBRATE_RUNS  5       /* Ortancası alınır */
#define FALLBACK_HZ     2000000000ull   /* Ölçüm başarısız olursa varsayılan: 2 GHz */

uint64_t arch_cycles(void)
{
    uint32_t lo, hi;
    __asm__ volatile ("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | lo;
}

static uint64_t measure_hz(void)
{
    uint16_t count = (uint16_t)(PIT_HZ * CALIBRATE_MS / 1000);  /* 11931 */

    /* Hoparlörü kapat, kanal 2'yi durdur, sayımı yükle. */
    uint8_t b = inb(PORT_B) & (uint8_t)~(PORT_B_SPEAKER | PORT_B_GATE2);
    outb(PORT_B, b);
    outb(PIT_COMMAND, PIT_CH2_ONESHOT);
    outb(PIT_CH2_DATA, count & 0xFF);
    outb(PIT_CH2_DATA, count >> 8);

    /* Kapıyı açınca sayım başlar; OUT2 sayım sıfıra inince 1 olur. */
    outb(PORT_B, b | PORT_B_GATE2);
    uint64_t start = arch_cycles();
    for (uint32_t guard = 0; !(inb(PORT_B) & PORT_B_OUT2); guard++)
        if (guard > 50000000u)          /* PIT cevap vermiyor: varsayılana düş */
            return 0;
    uint64_t end = arch_cycles();
    outb(PORT_B, b);                    /* Kanalı yine durdur */

    return (end - start) * (1000 / CALIBRATE_MS);
}

/* Tek ölçüme güvenmiyoruz: tam o sırada araya bir şey girerse (sanal makinenin
 * duraklaması, bellenimin SMI kesmesi) sonuç yanlış çıkar. Küçükten büyüğe dizip
 * ortadakini almak, tek tük bozuk ölçümleri eler. */
static uint64_t median_hz(void)
{
    uint64_t runs[CALIBRATE_RUNS];
    for (int i = 0; i < CALIBRATE_RUNS; i++) {
        uint64_t hz = measure_hz();
        if (hz == 0)
            return 0;
        int j = i;
        for (; j > 0 && runs[j - 1] > hz; j--)      /* Yerine yerleştir */
            runs[j] = runs[j - 1];
        runs[j] = hz;
    }
    return runs[CALIBRATE_RUNS / 2];
}

uint64_t arch_cycles_per_second(void)
{
    static uint64_t hz;                 /* İlk çağrıda bir kez ölçülür */
    if (hz == 0) {
        hz = median_hz();
        if (hz == 0)
            hz = FALLBACK_HZ;
    }
    return hz;
}
