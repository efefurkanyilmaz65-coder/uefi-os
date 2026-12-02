/*
 * console.h — Kernel'in metin çıkış katmanı.
 *
 * kprintf ve panic çıktıyı buraya verir; konsol da çıktıyı uygun yerlere
 * dağıtır. Şimdilik yalnızca seri port var; Aşama 4'te framebuffer'a yazı
 * eklendiğinde kprintf'i çağıran kodun değişmesi gerekmeyecek.
 */
#ifndef KERNEL_CONSOLE_H
#define KERNEL_CONSOLE_H

#include <stddef.h>

void console_putc(char c);
void console_write(const char *s, size_t len);

#endif /* KERNEL_CONSOLE_H */
