/*
 * string.h — Kernel'in kendi bellek/metin fonksiyonları (libc yok).
 *
 * İsimler ve imzalar standart C ile aynı tutuldu: gcc, memset/memcpy/memmove/
 * memcmp'in bu imzalarla var olduğunu varsayar ve kendiliğinden çağrı üretebilir.
 * -nostdinc ile derlendiğimiz için #include <string.h> sistemdeki glibc
 * başlığını değil, bu dosyayı bulur.
 */
#ifndef KERNEL_STRING_H
#define KERNEL_STRING_H

#include <stddef.h>

void *memset(void *dst, int c, size_t n);
void *memcpy(void *restrict dst, const void *restrict src, size_t n);
void *memmove(void *dst, const void *src, size_t n);
int memcmp(const void *a, const void *b, size_t n);

size_t strlen(const char *s);
size_t strnlen(const char *s, size_t max);
int strcmp(const char *a, const char *b);
int strncmp(const char *a, const char *b, size_t n);

/* Güvenli kopyalama: dst'yi her zaman sonlandırır (size > 0 ise),
 * src'nin uzunluğunu döner. Dönüş >= size ise metin kesilmiş demektir. */
size_t strlcpy(char *dst, const char *src, size_t size);

#endif /* KERNEL_STRING_H */
