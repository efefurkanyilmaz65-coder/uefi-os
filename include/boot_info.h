/*
 * boot_info.h — Bootloader ile kernel arasındaki sözleşme.
 *
 * Bu dosya hem bootloader (boot/uefi) hem kernel tarafından derlenir.
 * Kernel'in firmware'e (UEFI vb.) bağımlı olmaması için bootloader,
 * firmware'den öğrendiği her şeyi bu platformdan bağımsız yapıya çevirir.
 * İleride Raspberry Pi bootloader'ı da aynı yapıyı dolduracak.
 *
 * Kurallar:
 *  - Yalnızca sabit genişlikli tipler (uint64_t ...); işaretçi yok.
 *    Adresler uint64_t fiziksel adres olarak tutulur, böylece yapının
 *    düzeni derleyiciden/mimariden bağımsız kalır.
 *  - Yapı değişirse BOOT_INFO_VERSION artırılır.
 */
#ifndef BOOT_INFO_H
#define BOOT_INFO_H

#include <stdint.h>  /* -ffreestanding ile de kullanılabilen derleyici başlığı */

/* "BOOTINFO" ASCII baytlarının little-endian 64-bit karşılığı.
 * Kernel önce bunu kontrol eder: yanlış adrese atlandıysak hemen anlarız. */
#define BOOT_INFO_MAGIC   0x4F464E49544F4F42ULL
#define BOOT_INFO_VERSION 1

/* Kernel'in giriş noktası şu imzayla çağrılır (x86_64: System V ABI,
 * boot_info adresi RDI'da). Kesmeler kapalı; sayfalama açık ve bellek
 * birebir eşlenmiş (identity map: sanal adres = fiziksel adres). */

/* Bellek bölgesi tipleri (UEFI tiplerinin sadeleştirilmiş karşılığı). */
enum mem_type {
    MEM_USABLE = 1,             /* Boş RAM, kernel dilediğince kullanabilir */
    MEM_RESERVED,               /* Dokunma (firmware, runtime servisleri, bilinmeyen) */
    MEM_ACPI_RECLAIMABLE,       /* ACPI tabloları; okunduktan sonra kullanılabilir */
    MEM_ACPI_NVS,               /* ACPI'nin kalıcı alanı; asla dokunma */
    MEM_MMIO,                   /* Cihaz register'ları; RAM değil */
    MEM_BAD,                    /* Bozuk RAM */
    /* Bootloader/firmware'in geçici verisi. İçinde HÂLÂ kullanılan şeyler var:
     * bu boot_info yapısı, firmware'in sayfa tabloları, GDT/IDT.
     * Kernel kendi sayfa tablolarını ve GDT/IDT'sini kurup boot_info'yu
     * kopyaladıktan sonra burayı MEM_USABLE gibi kullanabilir. */
    MEM_BOOTLOADER_RECLAIMABLE,
    MEM_KERNEL,                 /* Kernel imajının yüklendiği bölge */
};

struct mem_region {
    uint64_t base;      /* Fiziksel başlangıç adresi (4 KiB hizalı) */
    uint64_t length;    /* Bayt cinsinden uzunluk */
    uint32_t type;      /* enum mem_type */
    uint32_t reserved;  /* Hizalama dolgusu; yapı 24 bayt */
};

/*
 * Doğrusal framebuffer. Piksel formatı renk maskeleriyle tarif edilir;
 * böylece kernel RGBX/BGRX/başka bir format ayrımını bilmek zorunda kalmaz:
 *   piksel = (r << red_shift) | (g << green_shift) | (b << blue_shift)
 * base == 0 ise framebuffer yok demektir.
 */
struct framebuffer_info {
    uint64_t base;          /* Fiziksel adres */
    uint64_t size;          /* Bayt cinsinden toplam boyut */
    uint32_t width;         /* Görünür genişlik (piksel) */
    uint32_t height;        /* Görünür yükseklik (piksel) */
    uint32_t pitch;         /* Bir satırın BAYT cinsinden uzunluğu (>= width * bpp/8) */
    uint32_t bpp;           /* Piksel başına bit (şimdilik hep 32) */
    uint8_t  red_shift,   red_size;
    uint8_t  green_shift, green_size;
    uint8_t  blue_shift,  blue_size;
    uint8_t  reserved[2];
};

struct boot_info {
    uint64_t magic;                 /* BOOT_INFO_MAGIC */
    uint32_t version;               /* BOOT_INFO_VERSION */
    uint32_t reserved0;

    struct framebuffer_info fb;

    uint64_t acpi_rsdp;             /* ACPI RSDP fiziksel adresi (PC), yoksa 0 */
    uint64_t dtb;                   /* Device Tree adresi (Pi / ARM), yoksa 0 */

    uint64_t kernel_phys_base;      /* Kernel'in yüklendiği fiziksel aralık */
    uint64_t kernel_phys_size;

    uint64_t mem_region_count;      /* mem_map[] dizisindeki girdi sayısı */
    struct mem_region mem_map[];    /* Adrese göre sıralı bellek haritası */
};

#endif /* BOOT_INFO_H */
