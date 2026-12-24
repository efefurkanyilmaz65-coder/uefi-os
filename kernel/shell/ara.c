/* ara.c — Önyükleme haritasındaki RAM bölgelerinde bayt dizisi arar. */
#include "arch.h"
#include "boot_info.h"
#include "kprintf.h"
#include "shell.h"
#include "string.h"

#define MAX_HITS 20u
#define MAX_HEX_BYTES 64u
#define CONTEXT 8u

struct search_hit {
    const struct mem_region *region;
    uint64_t base, end, address;
};

static const char *ram_name(uint32_t type)
{
    switch (type) {
    case MEM_USABLE:                 return "Usable";
    case MEM_KERNEL:                 return "Kernel";
    case MEM_BOOTLOADER_RECLAIMABLE: return "Boot reclaimable";
    default:                         return NULL;
    }
}

static int hex_digit(unsigned char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    c |= 0x20;
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

static size_t parse_hex(const char *input, uint8_t *out)
{
    size_t length = strlen(input);
    if (length % 2 || length > 2 * MAX_HEX_BYTES)
        return 0;
    for (size_t i = 0; i < length / 2; i++) {
        int high = hex_digit((unsigned char)input[2 * i]);
        int low = hex_digit((unsigned char)input[2 * i + 1]);
        if (high < 0 || low < 0)
            return 0;
        out[i] = (uint8_t)(high * 16 + low);
    }
    return length / 2;
}

static uint64_t scan_region(const struct mem_region *region, uint64_t base, uint64_t end,
                            const uint8_t *query, size_t size, uintptr_t skip,
                            struct search_hit *hits, uint64_t total)
{
    if (end - base < size)
        return total;
    for (uint64_t address = base; address <= end - size; address++) {
        const uint8_t *candidate = (const uint8_t *)(uintptr_t)address;
        if (*candidate != query[0] || memcmp(candidate, query, size) != 0)
            continue;
        /* -x ile çözülen geçici arama baytları aramanın sonucu değildir. */
        if (skip && address < skip + size && address + size > skip)
            continue;

        if (total < MAX_HITS)
            hits[total] = (struct search_hit){region, base, end, address};
        total++;
    }
    return total;
}

static void print_bytes(uint64_t from, uint64_t end)
{
    if (from == end)
        kprintf("-");
    while (from < end) {
        unsigned byte = *(const uint8_t *)(uintptr_t)from++;
        kprintf("%02X%s", byte, from < end ? " " : "");
    }
}

static void print_hit(const struct search_hit *hit, size_t size)
{
    uint64_t at = hit->address, after = at + size;
    uint64_t before = at - hit->base > CONTEXT ? at - CONTEXT : hit->base;
    uint64_t end = hit->end - after > CONTEXT ? after + CONTEXT : hit->end;

    kprintf("  0x%016llx [%s]  ", (unsigned long long)at, ram_name(hit->region->type));
    print_bytes(before, at);
    kprintf("  [eşleşme]  ");
    print_bytes(after, end);
    kprintf("\n");
}

static void command_ara(const struct command_args *args)
{
    uint8_t decoded[MAX_HEX_BYTES];
    bool hex_mode = args->argc == 3 && strcmp(args->argv[1], "-x") == 0;
    if (!hex_mode && args->argc != 2) {
        kprintf("Kullanım: ara <metin> | ara -x <onaltılık baytlar>\n");
        return;
    }

    const uint8_t *query = hex_mode ? decoded : (const uint8_t *)args->argv[1];
    size_t size = hex_mode ? parse_hex(args->argv[2], decoded) : strlen(args->argv[1]);
    if (!size) {
        kprintf("Arama dizisi boş veya geçersiz.\n");
        return;
    }
    if (!args->bi) {
        kprintf("Bellek haritası yok.\n");
        return;
    }

    struct search_hit hits[MAX_HITS];
    uint64_t scanned = 0, total = 0;
    uint64_t hz = arch_cycles_per_second();
    uint64_t start = arch_cycles();
    for (uint64_t i = 0; i < args->bi->mem_region_count; i++) {
        const struct mem_region *region = &args->bi->mem_map[i];
        if (!ram_name(region->type) || region->length > UINT64_MAX - region->base)
            continue;

        /* İlk sayfanın eşlenmiş olduğuna güvenme. Kalan RAM birebir eşlenir. */
        uint64_t end = region->base + region->length;
        uint64_t base = region->base < 4096 ? 4096 : region->base;
        if (base >= end)
            continue;
        scanned += end - base;
        total = scan_region(region, base, end, query, size,
                            hex_mode ? (uintptr_t)decoded : 0, hits, total);
    }
    uint64_t cycles = arch_cycles() - start;

    if (!hex_mode)
        kprintf("Aranan metin: %s\n", args->argv[1]);
    if (!total) {
        kprintf("Eşleşme bulunamadı.\n");
    } else {
        for (unsigned i = 0; i < total && i < MAX_HITS; i++)
            print_hit(&hits[i], size);
        kprintf("Toplam eşleşme: %llu\n", (unsigned long long)total);
        if (total > MAX_HITS)
            kprintf("İlk %u sonuç gösterildi.\n", MAX_HITS);
    }

    uint64_t per_ms = hz / 1000;
    if (per_ms)
        kprintf("Taranan: %llu bayt, süre: %llu ms\n",
                (unsigned long long)scanned, (unsigned long long)(cycles / per_ms));
    else
        kprintf("Taranan: %llu bayt, süre: %llu TSC çevrimi\n",
                (unsigned long long)scanned, (unsigned long long)cycles);
}

SHELL_COMMAND(ara, "ara", command_ara, "Bellek haritasındaki RAM bölgelerinde metin veya bayt arar.");
