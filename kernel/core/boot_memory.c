/* boot_memory.c — Açılış ve mem komutu için ortak bellek özeti. */
#include "boot_info.h"
#include "boot_memory.h"
#include "kprintf.h"

static const char *mem_type_name(uint32_t type)
{
    switch (type) {
    case MEM_USABLE:                 return "Usable";
    case MEM_RESERVED:               return "Reserved";
    case MEM_ACPI_RECLAIMABLE:       return "ACPI reclaimable";
    case MEM_ACPI_NVS:               return "ACPI NVS";
    case MEM_MMIO:                   return "MMIO";
    case MEM_BAD:                    return "Bad";
    case MEM_BOOTLOADER_RECLAIMABLE: return "Boot reclaimable";
    case MEM_KERNEL:                 return "Kernel";
    default:                         return "(bilinmeyen)";
    }
}

/* Boyutu okunabilir birimle yazar (KiB / MiB). */
static void print_size(uint64_t bytes)
{
    if (bytes >= 1024 * 1024)
        kprintf("%6llu MiB", (unsigned long long)(bytes / (1024 * 1024)));
    else
        kprintf("%6llu KiB", (unsigned long long)(bytes / 1024));
}

void boot_memory_print(const struct boot_info *bi, bool detailed)
{
    kprintf(detailed ? "\n--- Bellek haritasi (%llu bolge) ---\n"
                     : "Bellek özeti (%llu bölge)\n",
            (unsigned long long)bi->mem_region_count);
    uint64_t usable = 0, reclaimable = 0;
    for (uint64_t i = 0; i < bi->mem_region_count; i++) {
        const struct mem_region *r = &bi->mem_map[i];
        if (detailed) {
            kprintf("%3llu  0x%016llx - 0x%016llx ", (unsigned long long)i,
                    (unsigned long long)r->base, (unsigned long long)(r->base + r->length));
            print_size(r->length);
            kprintf("  %s\n", mem_type_name(r->type));
        }
        if (r->type == MEM_USABLE)
            usable += r->length;
        else if (r->type == MEM_BOOTLOADER_RECLAIMABLE)
            reclaimable += r->length;
    }
    kprintf("Usable           : ");
    print_size(usable);
    kprintf("\nBoot reclaimable : ");
    print_size(reclaimable);
    kprintf("\n");
}
