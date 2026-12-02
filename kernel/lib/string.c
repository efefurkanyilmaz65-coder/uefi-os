/*
 * string.c — Bellek ve metin fonksiyonları (libc yok, kendimiz yazıyoruz).
 *
 * gcc, -ffreestanding modunda bile memset/memcpy/memmove/memcmp'in var
 * olduğunu varsayar: struct kopyalama veya büyük diziyi sıfırlama gibi
 * işlemleri bu fonksiyonlara çağrıya dönüştürebilir. Bu yüzden kernel'de
 * bunlar her zaman bulunmalıdır.
 * (Makefile'daki -fno-tree-loop-distribute-patterns, gcc'nin aşağıdaki
 * döngüleri tekrar memset/memcpy çağrısına çevirip sonsuz özyineleme
 * yaratmasını engeller.)
 *
 * Bu sürümler bilerek basit (bayt bayt). Hız gerekirse ileride kelime
 * genişliğinde kopyalama veya mimariye özel sürümler (x86: rep movsb) eklenebilir.
 */
#include <stdint.h>
#include <string.h>

void *memset(void *dst, int c, size_t n)
{
    uint8_t *d = dst;
    while (n--)
        *d++ = (uint8_t)c;
    return dst;
}

void *memcpy(void *restrict dst, const void *restrict src, size_t n)
{
    uint8_t *d = dst;
    const uint8_t *s = src;
    while (n--)
        *d++ = *s++;
    return dst;
}

/* memmove: kaynak ve hedef çakışabilir. Hedef kaynağın ilerisindeyse
 * sondan başa kopyalamak gerekir, yoksa kaynak okunmadan ezilir. */
void *memmove(void *dst, const void *src, size_t n)
{
    uint8_t *d = dst;
    const uint8_t *s = src;
    if (d < s) {
        while (n--)
            *d++ = *s++;
    } else {
        d += n;
        s += n;
        while (n--)
            *--d = *--s;
    }
    return dst;
}

int memcmp(const void *a, const void *b, size_t n)
{
    const uint8_t *p = a, *q = b;
    for (; n--; p++, q++)
        if (*p != *q)
            return *p - *q;
    return 0;
}

size_t strlen(const char *s)
{
    const char *p = s;
    while (*p)
        p++;
    return (size_t)(p - s);
}

size_t strnlen(const char *s, size_t max)
{
    size_t n = 0;
    while (n < max && s[n])
        n++;
    return n;
}

/* Karşılaştırma unsigned char üzerinden yapılır (C standardı böyle ister):
 * aksi halde 0x80 üstü baytlar negatif sayılıp sıralama bozulurdu. */
int strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

int strncmp(const char *a, const char *b, size_t n)
{
    for (; n; n--, a++, b++) {
        if (*a != *b)
            return (unsigned char)*a - (unsigned char)*b;
        if (*a == '\0')
            return 0;
    }
    return 0;
}

size_t strlcpy(char *dst, const char *src, size_t size)
{
    size_t len = strlen(src);
    if (size > 0) {
        size_t n = len < size - 1 ? len : size - 1;  /* Sonlandırıcıya yer bırak */
        memcpy(dst, src, n);
        dst[n] = '\0';
    }
    return len;
}
