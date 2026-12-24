/*
 * acpi.c — ACPI tablolarından işlemci çekirdeklerini bulma.
 *
 * Bilgisayarda kaç çekirdek olduğunu bellenim bilir ve ACPI tablolarına yazar:
 *   RSDP (boot_info'da adresi var) → XSDT (diğer tabloların adres listesi)
 *   → MADT ("APIC" imzalı tablo): her çekirdek için bir kayıt.
 * Her tablonun baytlarının toplamı 0 olmalıdır; tutmuyorsa tabloya güvenmeyiz.
 *
 * Kaynak: ACPI Specification 6.5, 5.2.5 (RSDP), 5.2.8 (XSDT), 5.2.12 (MADT).
 */
#include <stdbool.h>
#include <stddef.h>
#include "acpi.h"
#include "string.h"

#define TABLE_HEADER 36             /* Bütün tabloların ortak başlığı */
#define MADT_ENTRIES 44             /* MADT'de kayıtların başladığı yer */
#define MADT_LOCAL_APIC   0         /* Numarası 8 bitlik çekirdek */
#define MADT_LOCAL_X2APIC 9         /* Numarası 32 bitlik çekirdek */
#define CPU_ENABLED       1

/* Tablolar hizasız alanlar içerir; baytları kopyalayarak okuruz. */
static uint32_t read32(const uint8_t *p) { uint32_t v; memcpy(&v, p, sizeof v); return v; }
static uint64_t read64(const uint8_t *p) { uint64_t v; memcpy(&v, p, sizeof v); return v; }

static bool checksum_ok(const uint8_t *p, size_t size)
{
    uint8_t sum = 0;
    for (size_t i = 0; i < size; i++)
        sum = (uint8_t)(sum + p[i]);
    return sum == 0;
}

/* XSDT'nin listesinde imzası name olan tabloyu bulur. */
static const uint8_t *find_table(uint64_t rsdp, const char *name)
{
    const uint8_t *r = (const uint8_t *)(uintptr_t)rsdp;
    /* Sürüm 2'den beri 64 bitlik XSDT var; UEFI bilgisayarların hepsinde bulunur. */
    if (!r || memcmp(r, "RSD PTR ", 8) != 0 || r[15] < 2 || !checksum_ok(r, 36))
        return NULL;
    const uint8_t *xsdt = (const uint8_t *)(uintptr_t)read64(r + 24);
    if (memcmp(xsdt, "XSDT", 4) != 0 || !checksum_ok(xsdt, read32(xsdt + 4)))
        return NULL;
    for (uint32_t off = TABLE_HEADER; off + 8 <= read32(xsdt + 4); off += 8) {
        const uint8_t *table = (const uint8_t *)(uintptr_t)read64(xsdt + off);
        if (memcmp(table, name, 4) == 0 && checksum_ok(table, read32(table + 4)))
            return table;
    }
    return NULL;
}

int acpi_list_cpus(uint64_t rsdp, uint32_t *ids, int max)
{
    const uint8_t *madt = find_table(rsdp, "APIC");
    int count = 0;
    if (!madt)
        return 0;
    /* Kayıtlar art arda: 1 bayt tür, 1 bayt uzunluk, sonra içerik. */
    for (uint32_t off = MADT_ENTRIES; off + 2 <= read32(madt + 4) && madt[off + 1] >= 2; off += madt[off + 1]) {
        const uint8_t *e = madt + off;
        uint32_t id, flags;
        if (e[0] == MADT_LOCAL_APIC) {
            id = e[3];
            flags = read32(e + 4);
        } else if (e[0] == MADT_LOCAL_X2APIC) {
            id = read32(e + 4);
            flags = read32(e + 8);
        } else {
            continue;               /* IOAPIC vb. */
        }
        if ((flags & CPU_ENABLED) && count < max)
            ids[count++] = id;
    }
    return count;
}
