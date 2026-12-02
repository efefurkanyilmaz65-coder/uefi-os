/*
 * ksym.c — Adres → fonksiyon adı ve çağrı yığını (mimariden bağımsız).
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "ksym.h"
#include "kprintf.h"

extern char __kernel_start[], __kernel_end[];

#define BACKTRACE_MAX 16

const char *ksym_lookup(uint64_t addr, uint64_t *offset)
{
    /* İkili arama: addr'den küçük ya da eşit en büyük başlangıç adresi.
     * Tablo adrese göre sıralı olduğu için en fazla log2(n) adım sürer. */
    if (ksym_count == 0 || addr < ksym_table[0].addr)
        return NULL;
    if (addr >= (uint64_t)(uintptr_t)__kernel_end)
        return NULL;
    uint32_t lo = 0, hi = ksym_count - 1;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo + 1) / 2;
        if (ksym_table[mid].addr <= addr)
            lo = mid;
        else
            hi = mid - 1;
    }
    if (offset)
        *offset = addr - ksym_table[lo].addr;
    return ksym_table[lo].name;
}

void ksym_print(uint64_t addr)
{
    uint64_t off;
    const char *name = ksym_lookup(addr, &off);
    if (name)
        kprintf("%s+0x%llx", name, (unsigned long long)off);
    else
        kprintf("?");
}

/* Bir çerçeve adresi güvenle okunabilir mi? Bozuk bir yığında rastgele bir adresi
 * okumak yeni bir istisnaya yol açar; bu yüzden yalnızca çekirdek imajının içindeki
 * (yığınlarımız .bss'te), 8 bayt hizalı adreslere bakıyoruz. */
static bool frame_ok(uint64_t fp)
{
    return fp != 0 && (fp & 7) == 0 &&
           fp >= (uint64_t)(uintptr_t)__kernel_start &&
           fp + 16 <= (uint64_t)(uintptr_t)__kernel_end;
}

void backtrace_print(uint64_t fp, int first)
{
    int n = first;
    while (frame_ok(fp) && n < first + BACKTRACE_MAX) {
        const uint64_t *frame = (const uint64_t *)(uintptr_t)fp;
        uint64_t next = frame[0];
        uint64_t ret = frame[1];
        if (ret == 0)
            break;
        kprintf("  #%-2d 0x%016llx  ", n, (unsigned long long)ret);
        /* Dönüş adresi call'ın ARKASINDAKİ komutu gösterir; çağrı başka bir
         * fonksiyonun son komutuysa adres bir sonraki fonksiyona düşebilir.
         * Adı ret - 1 ile aramak bunu önler. */
        uint64_t off;
        const char *name = ksym_lookup(ret - 1, &off);
        if (name)
            kprintf("%s+0x%llx\n", name, (unsigned long long)(off + 1));
        else
            kprintf("?\n");
        n++;
        /* Yığın aşağı büyür: çağıranın çerçevesi her zaman daha yüksek adreste.
         * Değilse zincir bozuk (ya da döngü var), dur. */
        if (next <= fp)
            break;
        fp = next;
    }
}
