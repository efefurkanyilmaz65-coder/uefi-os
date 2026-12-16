/*
 * pcspk.c — PC hoparlörü: PIT'in 2. kanalıyla kare dalga.
 *
 * PIT (8253/8254) 1.193.182 Hz'lik bir saatle beslenir. 2. kanalı "kare dalga"
 * moduna (mod 3) kurup bir bölen yüklersek çıkışı saniyede 1193182 / bölen kez
 * gidip gelir. Port 0x61'in iki biti bu çıkışı hoparlöre bağlar:
 *   bit 0 (GATE2): kanal 2 saysın
 *   bit 1 (SPKR) : kanal 2'nin çıkışı hoparlöre gitsin
 * Bit 0 ve 1 açıkken hoparlör istenen frekansta öter; kapatınca susar.
 *
 * Aynı kanal açılışta TSC'yi ölçmek için de kullanılır (tsc.c). O ölçüm
 * arch_cycles_per_second()'ın ilk çağrısında bir kez yapılır; piyano onu daha
 * önce çağırdığı için ikisi çakışmaz.
 *
 * Kaynak: OSDev Wiki "PC Speaker" ve "Programmable Interval Timer".
 * QEMU'da sesin duyulması için: -audiodev ... -machine pcspk-audiodev=... (run.sh).
 */
#include <stdbool.h>
#include <stdint.h>
#include "arch.h"
#include "x86_64.h"

#define PIT_HZ          1193182u
#define PIT_CH2_DATA    0x42
#define PIT_COMMAND     0x43
#define PIT_CH2_SQUARE  0xB6        /* Kanal 2, düşük+yüksek bayt, mod 3 (kare dalga), ikili */
#define PORT_B          0x61
#define PORT_B_GATE2    0x01
#define PORT_B_SPEAKER  0x02
#define PORT_B_OUT2     0x20        /* Okunur: kanal 2'nin çıkışı şu an 1 mi */

/* Son arch_speaker_tone'un yaptığı port yazmaları (gösterim için). */
static struct arch_io_write trace[4];
static int trace_len;

static void out_traced(uint16_t port, uint8_t val)
{
    outb(port, val);
    if (trace_len < 4)
        trace[trace_len++] = (struct arch_io_write){ port, val };
}

uint32_t arch_speaker_divisor(uint32_t centi_hz)
{
    if (centi_hz == 0)
        return 0;
    uint64_t div = ((uint64_t)PIT_HZ * 100 + centi_hz / 2) / centi_hz;   /* Yuvarla */
    if (div < 1)
        div = 1;
    if (div > 0xFFFF)               /* 16 bit: en düşük ~18,2 Hz */
        div = 0xFFFF;
    return (uint32_t)div;
}

uint32_t arch_speaker_tone(uint32_t centi_hz)
{
    uint32_t div = arch_speaker_divisor(centi_hz);
    if (div == 0) {
        arch_speaker_off();
        return 0;
    }
    trace_len = 0;
    out_traced(PIT_COMMAND, PIT_CH2_SQUARE);
    out_traced(PIT_CH2_DATA, div & 0xFF);
    out_traced(PIT_CH2_DATA, div >> 8);
    out_traced(PORT_B, inb(PORT_B) | PORT_B_GATE2 | PORT_B_SPEAKER);
    return div;
}

void arch_speaker_off(void)
{
    outb(PORT_B, inb(PORT_B) & (uint8_t)~(PORT_B_GATE2 | PORT_B_SPEAKER));
}

bool arch_speaker_level(void)
{
    return inb(PORT_B) & PORT_B_OUT2;
}

int arch_speaker_trace(struct arch_io_write *out, int max)
{
    int n = trace_len < max ? trace_len : max;
    for (int i = 0; i < n; i++)
        out[i] = trace[i];
    return n;
}
