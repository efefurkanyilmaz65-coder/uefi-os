/*
 * jail.h — Güvenilmeyen makine kodunu kullanıcı kipinde çalıştırma (arch/x86_64/cpu/jail.c).
 *
 * Kod yalnızca iki sayfa görür: kendi kodu (yazılamaz) ve kendi yığını (çalıştırılamaz).
 */
#ifndef KERNEL_JAIL_H
#define KERNEL_JAIL_H

#include <stdbool.h>
#include <stdint.h>

#define JAIL_CODE_SIZE 64           /* Bir programın en büyük boyu */
#define JAIL_TRACE     24
#define JAIL_TIMEOUT   32           /* Zamanlayıcı kesmesi durdurdu */

struct jail_result {
    int vector;                     /* Hangi istisnayla bitti, ya da JAIL_TIMEOUT */
    uint64_t offset;                /* Son komutun program içindeki yeri */
    uint64_t address;               /* Sayfa hatasıysa erişmek istediği adres */
    /* Yalnızca izlenerek çalıştırılınca: */
    uint64_t steps;                 /* Bitirilen komut sayısı */
    uint8_t trace[JAIL_TRACE];      /* İlk komutların program içindeki yerleri */
    int trace_count;
};

/* Hapishaneyi kurar / kaldırır. Zamanlayıcı yoksa false (sonsuz döngü durdurulamaz). */
bool jail_open(void);
void jail_close(void);

/* Programı bitene kadar çalıştırır. trace: her komuttan sonra durup kaydet. */
void jail_run(const uint8_t *code, int size, bool trace, struct jail_result *r);

/* Bilerek yazılmış saldırılar: koruma çalışmasa bilgisayar gerçekten zarar görürdü. */
struct jail_attack {
    const char *goal;
    uint8_t code[16];
    int size;
};
extern const struct jail_attack jail_attacks[];
extern const int jail_attack_count;

#endif /* KERNEL_JAIL_H */
