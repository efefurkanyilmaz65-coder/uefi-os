/*
 * panic.h — Kurtarılamayan hatalar için.
 *
 * panic(): mesajı dosya:satır bilgisiyle konsola yazar ve sistemi durdurur.
 * kassert(): koşul yanlışsa panic. Kernel'de "olmaması gereken" durumları
 * sessizce geçmek yerine yüksek sesle durmak, hatayı kaynağına yakın yakalatır.
 */
#ifndef KERNEL_PANIC_H
#define KERNEL_PANIC_H

_Noreturn void panic_at(const char *file, int line, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));

#define panic(...) panic_at(__FILE__, __LINE__, __VA_ARGS__)

/* do { } while (0): makro, if/else içinde tek bir ifade gibi davransın diye. */
#define kassert(expr)                                          \
    do {                                                       \
        if (!(expr))                                           \
            panic("kassert basarisiz: %s", #expr);             \
    } while (0)

#endif /* KERNEL_PANIC_H */
