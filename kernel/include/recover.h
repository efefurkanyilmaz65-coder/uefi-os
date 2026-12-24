/*
 * recover.h — İşlemci istisnasından kurtulma (uygulaması: arch/x86_64/cpu/recover.c).
 */
#ifndef KERNEL_RECOVER_H
#define KERNEL_RECOVER_H

#include <stdbool.h>
#include <stdint.h>

/* Yakalanan istisnanın raporu */
struct recover_report {
    uint64_t vector;            /* 0 = #DE, 6 = #UD, 13 = #GP, 14 = #PF ... */
    uint64_t error_code;
    uint64_t rip;               /* Hatayı yapan komutun adresi */
    uint64_t address;           /* #PF ise erişilmek istenen adres (CR2) */
    uint64_t cycles;            /* fn'in başlamasından kurtarılmaya kadar geçen TSC adımı */
};

/* fn(arg)'ı koruma altında çalıştırır. Normal biterse true döner. İşlemci istisnası
 * olursa sistem durmaz: rapor doldurulur ve false döner. İç içe kullanılamaz. */
bool recover_try(void (*fn)(void *), void *arg, struct recover_report *report);

#endif /* KERNEL_RECOVER_H */
