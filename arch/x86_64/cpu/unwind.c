/*
 * unwind.c — İstisna anından geriye çağrı yığını (x86_64).
 *
 * Normalde her fonksiyon girişte "push rbp; mov rbp, rsp" ile bir çerçeve kurar ve
 * RBP zinciri izlenerek çağıranlar bulunur (kernel/core/ksym.c, backtrace_print).
 * Ama iki durumda hata anındaki fonksiyonun kendi çerçevesi yoktur:
 *   1) gcc, yığın kullanmayan kısa (yaprak) fonksiyonlarda -fno-omit-frame-pointer
 *      verilse bile çerçeve kurmaz (ör. strlen, memcpy).
 *   2) Hata, fonksiyonun ilk iki komutu çalışmadan olmuştur.
 * Bu durumlarda RBP hâlâ ÇAĞIRANIN çerçevesini gösterir ve zinciri RBP'den izlersek
 * çağıran fonksiyon listede görünmez. Çözüm: dönüş adresini yığının tepesinden okumak.
 */
#include <stdbool.h>
#include <stdint.h>
#include "x86_64.h"
#include "kprintf.h"
#include "ksym.h"

extern char __kernel_start[], __kernel_end[];

static bool in_kernel(uint64_t addr, uint64_t len)
{
    return addr >= (uint64_t)(uintptr_t)__kernel_start &&
           addr + len <= (uint64_t)(uintptr_t)__kernel_end;
}

/* Bu adres gerçekten bir dönüş adresi mi? Dönüş adresinin hemen önünde bir call
 * komutu olmalı: "call rel32" (E8 + 4 bayt) ya da "call *%reg" (FF D0..D7). */
static bool looks_like_return(uint64_t ret)
{
    uint64_t off;
    if (!in_kernel(ret - 5, 5) || ksym_lookup(ret - 1, &off) == 0)
        return false;
    const uint8_t *p = (const uint8_t *)(uintptr_t)ret;
    return p[-5] == 0xE8 || (p[-2] == 0xFF && (p[-1] & 0xF8) == 0xD0);
}

void unwind_print(uint64_t rip, uint64_t rsp, uint64_t rbp)
{
    uint64_t off;
    const char *name = ksym_lookup(rip, &off);
    int next = 1;

    if (name) {
        const uint8_t *start = (const uint8_t *)(uintptr_t)(rip - off);
        /* push %rbp = 55, mov %rsp,%rbp = 48 89 E5 */
        bool has_frame = start[0] == 0x55 && start[1] == 0x48 && start[2] == 0x89 && start[3] == 0xE5;
        bool frame_ready = has_frame && off >= 4;

        if (!frame_ready) {
            /* Çerçeve yok ya da henüz kurulmadı: dönüş adresi yığının tepesine yakın.
             * "push rbp" çalıştıysa (off == 1) tam bir sekizli yukarıda. Çerçevesiz bir
             * fonksiyon önce birkaç register itmiş olabilir; bu yüzden en fazla 4 yuvaya
             * bakıp önünde call komutu olan ilk adresi alıyoruz. */
            uint64_t first = rsp + ((has_frame && off >= 1) ? 8 : 0);
            int slots = has_frame ? 1 : 4;
            for (int i = 0; i < slots; i++) {
                uint64_t slot = first + 8 * (uint64_t)i;
                if (!in_kernel(slot, 8))
                    break;
                uint64_t ret = *(const uint64_t *)(uintptr_t)slot;
                if (looks_like_return(ret)) {
                    uint64_t o;
                    const char *caller = ksym_lookup(ret - 1, &o);
                    kprintf("  #%-2d 0x%016llx  %s+0x%llx\n", next, (unsigned long long)ret,
                            caller, (unsigned long long)(o + 1));
                    next++;
                    break;
                }
            }
        }
    }
    /* Geri kalanı RBP zinciri. (Çerçeve hazırsa RBP bu fonksiyonun, değilse
     * çağıranın çerçevesidir; iki durumda da doğru yerden devam eder.) */
    backtrace_print(rbp, next);
}
