/*
 * main.c — Kernel'in mimariden bağımsız giriş noktası.
 *
 * Buraya gelindiğinde: mimariye özel giriş kodu (arch/<mimari>/entry.*)
 * kendi yığınını kurmuş ve .bss'i sıfırlamıştır; yani standart bir C ortamı
 * vardır (libc hariç). Firmware (UEFI) yok: tüm bilgi boot_info'dan gelir.
 *
 * Bu dosyada inline asm, port I/O, özel register erişimi YOKTUR;
 * donanıma yalnızca arch.h arayüzü üzerinden dokunulur.
 */
#include <stddef.h>
#include <stdint.h>
#include "boot_info.h"
#include "arch.h"
#include "fb.h"
#include "fbcon.h"
#include "font.h"
#include "keyboard.h"
#include "kprintf.h"
#include "line.h"
#include "panic.h"
#include "selftest.h"
#include "demo.h"

/* Linker script'in tanımladığı semboller. Değerleri yoktur, yalnızca
 * ADRESLERİ anlamlıdır: &__kernel_start kernel'in ilk baytının adresidir. */
extern char __kernel_start[], __kernel_end[];
extern char __bss_start[], __bss_end[];

_Noreturn void kernel_main(struct boot_info *bi);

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

static void print_boot_info(const struct boot_info *bi)
{
    const struct framebuffer_info *fb = &bi->fb;

    kprintf("boot_info    : %p\n", (const void *)bi);
    kprintf("Kernel       : 0x%08llx - 0x%08llx (bss 0x%08llx - 0x%08llx)\n",
            (unsigned long long)(uintptr_t)__kernel_start,
            (unsigned long long)(uintptr_t)__kernel_end,
            (unsigned long long)(uintptr_t)__bss_start,
            (unsigned long long)(uintptr_t)__bss_end);
    kprintf("ACPI RSDP    : 0x%08llx\n", (unsigned long long)bi->acpi_rsdp);
    kprintf("Framebuffer  : %ux%u, pitch %u, %u bpp, R/G/B kaydirma %u/%u/%u, adres 0x%llx\n",
            fb->width, fb->height, fb->pitch, fb->bpp,
            fb->red_shift, fb->green_shift, fb->blue_shift,
            (unsigned long long)fb->base);

    kprintf("\n--- Bellek haritasi (%llu bolge) ---\n",
            (unsigned long long)bi->mem_region_count);
    uint64_t usable = 0, reclaimable = 0;
    for (uint64_t i = 0; i < bi->mem_region_count; i++) {
        const struct mem_region *r = &bi->mem_map[i];
        kprintf("%3llu  0x%016llx - 0x%016llx ", (unsigned long long)i,
                (unsigned long long)r->base, (unsigned long long)(r->base + r->length));
        print_size(r->length);
        kprintf("  %s\n", mem_type_name(r->type));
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

/* Ekran konsolunu başlat: framebuffer + font → metin ızgarası. */
static void init_screen(const struct boot_info *bi)
{
    if (!fb_init(&bi->fb)) {
        kprintf("Framebuffer desteklenmiyor, yalnizca seri port kullanilacak\n");
        return;
    }
    if (!font_load(font_psf_start, (size_t)(font_psf_end - font_psf_start))) {
        kprintf("Gomulu font okunamadi, yalnizca seri port kullanilacak\n");
        return;
    }
    if (!fbcon_init())
        kprintf("fbcon baslatilamadi\n");
}

/* Konsolun yeteneklerini gösteren başlık: Türkçe karakterler ve renkler. */
static void print_banner(void)
{
    kprintf(ANSI_BOLD ANSI_CYAN "UEFI OS" ANSI_RESET " - x86_64 - "
            ANSI_BOLD ANSI_YELLOW "Aşama 4: Framebuffer metin konsolu" ANSI_RESET "\n");
    kprintf("Konsol: %ux%u karakter, font %ux%u piksel\n",
            fbcon_cols(), fbcon_rows(), font_width(), font_height());
    kprintf("Türkçe: çÇ ğĞ ıİ öÖ şŞ üÜ  -  \"Pijamalı hasta yağız şoföre çabucak güvendi.\"\n");
    kprintf("Kutu  : ┌──────┐ │ OK │ └──────┘   Yedek glif: \xF0\x9F\x98\x80\n");

    /* 16 renklik palet: önce normal (30-37), sonra parlak (90-97) */
    kprintf("Renkler: ");
    for (int i = 0; i < 8; i++)
        kprintf("\033[%dm\033[%dm %d ", 40 + i, i == 0 ? 97 : 30, i);
    kprintf(ANSI_RESET "\n         ");
    for (int i = 0; i < 8; i++)
        kprintf("\033[%dm\033[30m %d ", 100 + i, i + 8);
    kprintf(ANSI_RESET "\n\n");
}

/* arch/<mimari>/entry.* buraya, yığını kurup .bss'i sıfırladıktan sonra gelir. */
_Noreturn void kernel_main(struct boot_info *bi)
{
    arch_early_init();  /* Seri port: bundan sonra kprintf çalışır */
    kprintf("\n=== Kernel basladi ===\n");

    /* Yanlış bir adres ya da uyumsuz bir bootloader ile gelmiş olabiliriz. */
    if (bi == NULL || bi->magic != BOOT_INFO_MAGIC)
        panic("boot_info gecersiz (adres %p)", (void *)bi);
    if (bi->version != BOOT_INFO_VERSION)
        panic("boot_info surumu %u, beklenen %u", bi->version, BOOT_INFO_VERSION);

    /* Bundan sonra kprintf hem seri porta hem ekrana yazar. */
    init_screen(bi);
    print_banner();

    /* Kesme altyapısı (şimdilik GDT, TSS ve IDT). Ekran hazır olduktan sonra kurulur
     * ki bir istisna olursa ekrana yazılabilsin; selftest'ten ÖNCE kurulur ki
     * selftest istisna yakalamayı (int3) da sınayabilsin. */
    arch_interrupts_init();
    kprintf("Kesmeler: kendi GDT, TSS ve IDT'miz kuruldu (32 işlemci istisnası yakalanıyor)\n");

    /* Kendi kütüphanemiz (kprintf, string, utf8, font, istisnalar) doğru çalışıyor mu? */
    if (!selftest_run())
        panic("selftest basarisiz");

    /* Bellek haritası ekrana sığmayacak kadar uzun: kaydırma da sınanmış olur. */
    print_boot_info(bi);

    /* Test betiği (run.sh --test) seri port logunda bu satırı arar. */
    kprintf("\n" ANSI_BOLD ANSI_GREEN "Kernel: Asama 4 tamamlandi" ANSI_RESET "\n");

#ifdef CRASH_TEST
    /* make run CRASH=ud gibi derlendiyse: istisna ekranını göstermek için bilerek hata üret. */
    kprintf("\nCRASH=%s: bilerek istisna üretiliyor...\n", CRASH_TEST);
    arch_crash_test(CRASH_TEST);
#endif

#ifdef SNOW_DEMO
    /* make run DEMO=kar ile derlendiyse: dönen 3D kar tanesi. Esc ile buraya döner. */
    snowflake_demo();
#endif

    if (!keyboard_init()) {
        kprintf("Klavye denetleyicisi cevap vermedi.\n");
        arch_halt();
    }

    kprintf("\nSatır düzenleyici (Türkçe Q)\n");
    for (;;)
        line_read();  /* Y5'te tamamlanan satır komut ayrıştırıcıya verilecek. */
}
