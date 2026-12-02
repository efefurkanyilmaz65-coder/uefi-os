/*
 * console.c — Metin çıkışını hedeflere dağıtır.
 *
 * Hedefler: seri port (her zaman, en erken andan itibaren) ve framebuffer
 * metin konsolu (fbcon_init başarılı olduktan sonra). Seri port, ekran
 * çalışmasa bile hata ayıklamanın yedek kanalıdır.
 */
#include "console.h"
#include "arch.h"
#include "fbcon.h"

void console_putc(char c)
{
    /* Seri terminaller satır başına dönmek için CR+LF bekler. */
    if (c == '\n')
        arch_serial_putc('\r');
    arch_serial_putc(c);

    fbcon_putc(c);  /* Henüz başlatılmadıysa hiçbir şey yapmaz */
}

void console_write(const char *s, size_t len)
{
    for (size_t i = 0; i < len; i++)
        console_putc(s[i]);
}
