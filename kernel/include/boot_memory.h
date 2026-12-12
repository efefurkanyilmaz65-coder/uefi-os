/* boot_memory.h — Önyükleme bellek haritasının konsol çıktısı. */
#ifndef KERNEL_BOOT_MEMORY_H
#define KERNEL_BOOT_MEMORY_H

#include <stdbool.h>

struct boot_info;

/* Ayrıntılı modda bölgeleri ve özeti, diğer modda yalnızca özeti yazar. */
void boot_memory_print(const struct boot_info *bi, bool detailed);

#endif /* KERNEL_BOOT_MEMORY_H */
