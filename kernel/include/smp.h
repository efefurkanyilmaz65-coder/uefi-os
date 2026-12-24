/*
 * smp.h — İşlemcinin diğer çekirdeklerini çalıştırma (arch/x86_64/cpu/smp.c).
 *
 * Çekirdek 0, açılıştan beri çalışan ana çekirdektir. Diğerleri yalnızca smp_wake ile
 * smp_sleep arasında uyanıktır. kprintf ve klavye yalnızca ana çekirdeğe aittir.
 */
#ifndef KERNEL_SMP_H
#define KERNEL_SMP_H

#include <stdbool.h>
#include <stdint.h>

#define SMP_MAX_CORES 32

struct boot_info;

/* Çekirdekleri listeler, sayısını döner (ACPI yoksa 1). */
int smp_detect(const struct boot_info *bi);
uint32_t smp_apic_id(int core);

/* core'u uyandırır. *cycles: uyandırma sinyalinden ilk komutlarına kadar geçen TSC adımı. */
bool smp_wake(int core, uint64_t *cycles);

/* fn(core)'u 0..cores-1 çekirdeklerinde aynı anda çalıştırır, hepsi bitince döner. */
void smp_run(void (*fn)(int core), int cores);

/* Ana çekirdek dışındakileri yeniden uyutur. */
void smp_sleep(void);

#endif /* KERNEL_SMP_H */
