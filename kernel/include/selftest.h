/*
 * selftest.h — Açılışta kernel kütüphanesinin (kprintf, string) kendini sınaması.
 */
#ifndef KERNEL_SELFTEST_H
#define KERNEL_SELFTEST_H

#include <stdbool.h>

/* Tüm testleri çalıştırır, sonucu konsola yazar. Hepsi geçtiyse true. */
bool selftest_run(void);

#endif /* KERNEL_SELFTEST_H */
