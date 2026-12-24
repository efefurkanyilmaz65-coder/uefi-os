/*
 * jit.h — Çalışırken makine kodu üretme (uygulaması: arch/x86_64/cpu/jit.c).
 *
 * Her çağrı belleğe birkaç komut yazar. Sonuç hep tek bir "biriktirici"de tutulur;
 * iki işlenenli işlemlerde soldaki değer önce jit_push ile yığına konur:
 *     sol ; jit_push ; sağ ; jit_binary('+')
 */
#ifndef KERNEL_JIT_H
#define KERNEL_JIT_H

#include <stdbool.h>
#include <stdint.h>

/* Üretilen fonksiyonun biçimi */
typedef int (*jit_function)(int x, int y, int t);

struct jit_code {
    uint8_t bytes[2048];
    int size;
    int starts[512];            /* Her komutun bytes içindeki başlangıcı */
    int count;                  /* Komut sayısı */
    bool overflow;
};

void jit_begin(struct jit_code *code);
void jit_load_variable(char name);          /* 'x', 'y' ya da 't' */
void jit_load_number(int32_t value);
void jit_push(void);
void jit_binary(char op);                   /* + - * / % & | ^ ; sıfıra bölme 0 verir */
void jit_negate(void);
void jit_call(int (*fn)(int));              /* biriktirici = fn(biriktirici) */

/* Kodu bitirir ve çalıştırılabilir yapar. Yer yetmediyse NULL. */
jit_function jit_end(void);

/* Başka bir çekirdekte üretilmiş kodu çalıştırmadan önce çağrılır. */
void jit_sync(void);

#endif /* KERNEL_JIT_H */
