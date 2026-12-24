/* cekirdekler.c — "çekirdekler" komutu: bilgisayardaki işlemci çekirdekleri. */
#include "acpi.h"
#include "boot_info.h"
#include "kprintf.h"
#include "shell.h"

#define MAX_CORES 32

static void command_cekirdekler(const struct command_args *args)
{
    if (args->argc != 1) {
        kprintf("Kullanım: çekirdekler\n");
        return;
    }
    uint32_t ids[MAX_CORES];
    int count = acpi_list_cpus(args->bi->acpi_rsdp, ids, MAX_CORES);
    if (count == 0) {
        kprintf("ACPI tablolarında çekirdek listesi bulunamadı.\n");
        return;
    }
    kprintf("Bu bilgisayarda %d çekirdek var. APIC numaraları:", count);
    for (int i = 0; i < count; i++)
        kprintf(" %u", ids[i]);
    kprintf("\n");
}

SHELL_COMMAND(cekirdekler, "çekirdekler", command_cekirdekler,
              "İşlemcinin diğer çekirdeklerini gösterir.");
