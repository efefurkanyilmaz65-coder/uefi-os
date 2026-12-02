/*
 * panic.c — Kurtarılamayan hata: mesajı yaz ve dur.
 */
#include <stdbool.h>
#include <stdint.h>
#include "panic.h"
#include "kprintf.h"
#include "arch.h"
#include "ksym.h"

_Noreturn void panic_at(const char *file, int line, const char *fmt, ...)
{
    /* panic sırasında yine panic olursa (ör. kprintf içinde bir hata)
     * sonsuz özyinelemeye girmemek için ikinci seferde doğrudan dur. */
    static bool in_panic;
    if (in_panic)
        arch_halt();
    in_panic = true;

    va_list ap;
    va_start(ap, fmt);
    kprintf("\n*** KERNEL PANIC (%s:%d) ***\n", file, line);
    kvprintf(fmt, ap);
    /* panic'i kimin, hangi çağrı zinciriyle çağırdığını göster. Başlangıç, panic_at'in
     * kendi çerçevesi: ilk satır panic'i çağıran fonksiyon olur. */
    kprintf("\n\nÇağrı yığını (en son çağrılan en üstte):\n");
    backtrace_print((uint64_t)(uintptr_t)__builtin_frame_address(0), 1);
    kprintf("\nSistem durduruldu.\n");
    va_end(ap);

    arch_halt();
}
