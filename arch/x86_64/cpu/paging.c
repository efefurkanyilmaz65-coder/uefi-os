/*
 * paging.c — Sayfa tablolarını okuma (x86_64).
 *
 * İşlemci her adresi dört basamaklı bir tabloyla çevirir: PML4 → PDPT → PD → PT.
 * Adresin 9'ar bitlik parçaları her basamakta hangi satıra bakılacağını söyler.
 * Satırın P biti 0 ise o adres yoktur; okumak sayfa hatası (#PF) üretir.
 * Kaynak: Intel SDM Cilt 3A, 5.5 "4-Level Paging".
 */
#include <stdbool.h>
#include <stdint.h>
#include "arch.h"

#define PTE_PRESENT 0x001
#define PTE_LARGE   0x080       /* Bu satır alt tablo değil, büyük sayfa (1 GiB / 2 MiB) */
#define PTE_ADDRESS 0x000FFFFFFFFFF000ull
#define CR4_LA57    (1ull << 12)

bool arch_address_mapped(uint64_t address)
{
    uint64_t cr3, cr4;
    __asm__ volatile ("mov %%cr3, %0" : "=r"(cr3));
    __asm__ volatile ("mov %%cr4, %0" : "=r"(cr4));

    uint64_t table = cr3 & PTE_ADDRESS;
    /* Beş basamaklı sayfalama açıksa en üstte bir tablo daha var (bit 48-56). */
    for (int shift = cr4 & CR4_LA57 ? 48 : 39; shift >= 12; shift -= 9) {
        uint64_t entry = ((const uint64_t *)(uintptr_t)table)[(address >> shift) & 511];
        if (!(entry & PTE_PRESENT))
            return false;
        if (shift <= 30 && shift > 12 && (entry & PTE_LARGE))
            return true;
        table = entry & PTE_ADDRESS;
    }
    return true;
}
