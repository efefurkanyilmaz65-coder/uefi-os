/*
 * serial.c — x86_64 seri port (COM1, 16550 UART) sürücüsü.
 *
 * QEMU bu çıktıyı -serial ile terminale ya da build/x86_64/serial.log'a yönlendirir.
 */
#include "arch.h"
#include "x86_64.h"

#define COM1 0x3F8  /* COM1'in taban I/O portu; register'lar bunun üstüne offset */

void serial_init(void)
{
    /* Firmware COM1'i zaten ayarlamış olabilir; yine de kendimiz ayarlıyoruz,
     * kernel firmware'in bıraktığı duruma güvenmemeli. */
    outb(COM1 + 1, 0x00);  /* IER: UART kesmelerini kapat (henüz IDT yok) */
    outb(COM1 + 3, 0x80);  /* LCR: DLAB=1 → port 0/1 artık hız böleni register'ı */
    outb(COM1 + 0, 0x01);  /* Bölen düşük bayt: 115200 / 1 = 115200 baud */
    outb(COM1 + 1, 0x00);  /* Bölen yüksek bayt */
    outb(COM1 + 3, 0x03);  /* LCR: 8 bit veri, parity yok, 1 stop bit (8N1); DLAB=0 */
    outb(COM1 + 2, 0xC7);  /* FCR: FIFO'yu aç, alma/gönderme FIFO'larını temizle */
    outb(COM1 + 4, 0x03);  /* MCR: DTR + RTS hatlarını etkinleştir */
}

void arch_serial_putc(char c)
{
    /* LSR bit 5 (THRE): gönderme register'ı boş, yeni bayt yazılabilir. */
    while ((inb(COM1 + 5) & 0x20) == 0)
        ;
    outb(COM1 + 0, (uint8_t)c);
}
