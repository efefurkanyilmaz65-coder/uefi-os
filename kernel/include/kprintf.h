/*
 * kprintf.h — Kernel'in printf ailesi.
 *
 * Desteklenen format: %[bayraklar][genişlik][.hassasiyet][uzunluk]dönüşüm
 *   bayraklar : -  (sola yasla)   0  (sıfırla doldur)   #  (%x/%o için 0x/0 öneki)
 *   genişlik  : sayı ya da *      hassasiyet: .sayı ya da .*
 *   uzunluk   : hh h l ll z
 *   dönüşüm   : d i u x X o c s p %
 * %p her zaman 0x + 16 onaltılık basamak yazar (adresler hizalı görünsün diye).
 *
 * format(printf, ...) özniteliği sayesinde gcc, standart printf'te olduğu gibi
 * format/argüman tipi uyuşmazlıklarını derleme anında uyarır.
 */
#ifndef KERNEL_KPRINTF_H
#define KERNEL_KPRINTF_H

#include <stdarg.h>
#include <stddef.h>

/* Konsola yazar; yazılan karakter sayısını döner. */
int kprintf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
int kvprintf(const char *fmt, va_list ap);

/* Tampona yazar; tampon her zaman sonlandırılır (size > 0 ise).
 * Dönüş: tampon yeterince büyük olsaydı yazılacak karakter sayısı (C99 snprintf gibi). */
int ksnprintf(char *buf, size_t size, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
int kvsnprintf(char *buf, size_t size, const char *fmt, va_list ap);

#endif /* KERNEL_KPRINTF_H */
