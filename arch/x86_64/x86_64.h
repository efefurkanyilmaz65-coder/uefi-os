/*
 * x86_64.h — x86_64 katmanının İÇ başlığı.
 *
 * Yalnızca arch/x86_64/ altındaki dosyalar kullanır; ortak kernel kodu
 * bunu include etmez (ortak arayüz kernel/include/arch.h'tedir).
 */
#ifndef ARCH_X86_64_H
#define ARCH_X86_64_H

#include <stdint.h>

/*
 * Port I/O: x86'da bazı cihazların register'larına bellek adresiyle değil,
 * ayrı bir 64K'lık "I/O port" adres alanı üzerinden in/out komutlarıyla
 * erişilir. ARM'da böyle bir alan yoktur (her şey MMIO).
 */

/* outb: AL'deki baytı DX'teki porta yaz. "Nd": port 0-255 ise sabit, değilse DX. */
static inline void outb(uint16_t port, uint8_t val)
{
    __asm__ volatile ("outb %0, %1" : : "a"(val), "Nd"(port));
}

/* inb: porttan bir bayt oku. */
static inline uint8_t inb(uint16_t port)
{
    uint8_t val;
    __asm__ volatile ("inb %1, %0" : "=a"(val) : "Nd"(port));
    return val;
}

/* drivers/serial.c */
void serial_init(void);

#endif /* ARCH_X86_64_H */
