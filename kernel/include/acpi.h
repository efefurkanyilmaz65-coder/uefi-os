/* acpi.h — Bellenimin bıraktığı ACPI tablolarını okuma (kernel/lib/acpi.c). */
#ifndef KERNEL_ACPI_H
#define KERNEL_ACPI_H

#include <stdint.h>

/* Kullanılabilir işlemci çekirdeklerinin APIC numaralarını ids'e yazar, sayısını döner.
 * Tablolar yoksa ya da bozuksa 0. rsdp: boot_info.acpi_rsdp. */
int acpi_list_cpus(uint64_t rsdp, uint32_t *ids, int max);

#endif /* KERNEL_ACPI_H */
