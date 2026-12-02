/*
 * ksym.h — Çekirdeğin kendi sembol tablosu ve çağrı yığını (mimariden bağımsız).
 *
 * Derleme iki geçişte yapılır (Makefile): önce çekirdek bağlanır, nm ile fonksiyon
 * adları ve adresleri çıkarılır, bu liste C dizisine çevrilip çekirdeğe gömülür ve
 * çekirdek yeniden bağlanır. Böylece bir hata anında "0x1042e0" yerine
 * "kernel_main+0x1f3" yazabiliyoruz.
 */
#ifndef KERNEL_KSYM_H
#define KERNEL_KSYM_H

#include <stdint.h>

struct ksym {
    uint64_t addr;          /* Fonksiyonun başlangıç adresi */
    const char *name;
};

/* tools/gen_ksyms.sh'in ürettiği tablo: adrese göre sıralı. */
extern const struct ksym ksym_table[];
extern const uint32_t ksym_count;

/* addr'yi içeren fonksiyonun adını döner, *offset'e fonksiyon başından uzaklığı yazar.
 * Bulunamazsa NULL. */
const char *ksym_lookup(uint64_t addr, uint64_t *offset);

/* "kernel_main+0x1f3" biçiminde yazar; bulunamazsa "?". */
void ksym_print(uint64_t addr);

/* Çerçeve işaretçisi (frame pointer) zincirini izleyip çağıranları yazar.
 * fp: başlanacak çerçeve (x86_64'te RBP); first: ilk satırın numarası.
 * Her çerçevede [fp] = bir önceki çerçeve, [fp + 8] = dönüş adresi. */
void backtrace_print(uint64_t fp, int first);

#endif /* KERNEL_KSYM_H */
