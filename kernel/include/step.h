/*
 * step.h — Bir fonksiyonu komut komut çalıştırma (uygulaması: arch/x86_64/cpu/step.c).
 */
#ifndef KERNEL_STEP_H
#define KERNEL_STEP_H

#include <stdbool.h>
#include <stdint.h>

#define STEP_REGS 16

/* İki komut arasında işlemcinin durumu */
struct step_state {
    uint64_t pc;                /* Sıradaki komutun adresi (x86_64: RIP) */
    uint64_t flags;
    uint64_t regs[STEP_REGS];
};
extern const char *const step_reg_names[STEP_REGS];

/* fn(arg)'ı çalıştırır; işlemci HER komuttan sonra durup on_step'i çağırır. İlk çağrı
 * hiçbir komut çalışmadan öncedir, sonuncusu fn'in dönüş komutundan sonra: n komut için
 * n + 1 çağrı. on_step false dönerse fn'in kalanı normal hızda, durmadan çalışır. */
void step_run(void (*fn)(void *), void *arg, bool (*on_step)(const struct step_state *));

/* Komutun adı ("cmp") ve Türkçesi ("karşılaştır"). Bilinmiyorsa "?" ve "". Komut başka
 * yere atlayabiliyorsa bayt uzunluğunu, yoksa 0 döner (onlarda uzunluk, bir sonraki
 * komutun adresinden belli olur). */
int step_describe(uint64_t pc, const char **name, const char **meaning);

/* Bilinen sayıda (22) komut çalıştıran küçük fonksiyon: açılış testi sayıyı denetler. */
void step_sample(void *unused);
#define STEP_SAMPLE_COUNT 22

#endif /* KERNEL_STEP_H */
