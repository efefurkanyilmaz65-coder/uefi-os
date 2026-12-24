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
#include "x86_64.h"

#define PTE_PRESENT 0x001
#define PTE_NX      (1ull << 63)    /* Bu sayfadaki baytlar komut olarak çalıştırılamaz */
#define PTE_LARGE   0x080       /* Bu satır alt tablo değil, büyük sayfa (1 GiB / 2 MiB) */
#define PTE_ADDRESS 0x000FFFFFFFFFF000ull
#define CR4_LA57    (1ull << 12)

/* Adresin tablolardaki yolunu izler; clear'daki bitleri yoldaki her satırdan siler. */
static bool walk(uint64_t address, uint64_t clear)
{
    uint64_t cr3, cr4;
    __asm__ volatile ("mov %%cr3, %0" : "=r"(cr3));
    __asm__ volatile ("mov %%cr4, %0" : "=r"(cr4));

    uint64_t table = cr3 & PTE_ADDRESS;
    /* Beş basamaklı sayfalama açıksa en üstte bir tablo daha var (bit 48-56). */
    for (int shift = cr4 & CR4_LA57 ? 48 : 39; shift >= 12; shift -= 9) {
        uint64_t *slot = &((uint64_t *)(uintptr_t)table)[(address >> shift) & 511];
        uint64_t entry = *slot;
        if (!(entry & PTE_PRESENT))
            return false;
        if (entry & clear)
            *slot = entry &= ~clear;
        if (shift <= 30 && shift > 12 && (entry & PTE_LARGE))
            return true;
        table = entry & PTE_ADDRESS;
    }
    return true;
}

bool arch_address_mapped(uint64_t address)
{
    return walk(address, 0);
}

void page_make_executable(uint64_t address)
{
    /* Bellenim kendi sayfa tablolarını yazmaya karşı korumuş olabilir. CR0'ın WP biti
     * (16) kapalıyken çekirdek salt okunur sayfalara da yazabilir. */
    uint64_t cr0;
    __asm__ volatile ("mov %%cr0, %0" : "=r"(cr0));
    __asm__ volatile ("mov %0, %%cr0" : : "r"(cr0 & ~(1ull << 16)));
    walk(address, PTE_NX);
    __asm__ volatile ("mov %0, %%cr0" : : "r"(cr0));
    __asm__ volatile ("invlpg (%0)" : : "r"(address) : "memory");
}
