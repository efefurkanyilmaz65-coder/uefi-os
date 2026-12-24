/* formula.h — "x^y+t" gibi bir formülü makine koduna çevirir (kernel/lib/formula.c). */
#ifndef KERNEL_FORMULA_H
#define KERNEL_FORMULA_H

#include "jit.h"

/* Başarılıysa çalıştırılabilir fonksiyonu döner. Hata varsa NULL döner ve *error_at
 * formülde sorunun olduğu yeri gösterir. İşleçler C'deki öncelikle: | ^ & +- * / %
 * Ayrıca parantez, eksi işareti ve sin(a): 256 tam tur, sonuç -128..128. */
jit_function formula_compile(const char *text, struct jit_code *code, int *error_at);

#endif /* KERNEL_FORMULA_H */
