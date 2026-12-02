/*
 * elf.h — Kernel'i yüklemek için gereken kadar ELF64 tanımı.
 *
 * Sistemdeki <elf.h> glibc'ye ait (başka glibc başlıklarını çeker);
 * freestanding bootloader'da onu kullanmak yerine ihtiyacımız olan
 * birkaç yapıyı ELF spesifikasyonundan kendimiz tanımlıyoruz.
 */
#ifndef BOOT_ELF_H
#define BOOT_ELF_H

#include <stdint.h>

/* e_ident[] dizisindeki alanların indeksleri ve beklenen değerler */
#define EI_MAG0     0       /* 0x7F 'E' 'L' 'F' */
#define EI_CLASS    4
#define EI_DATA     5
#define EI_NIDENT   16
#define ELFCLASS64  2       /* 64-bit nesne */
#define ELFDATA2LSB 1       /* Little-endian */

#define ET_EXEC     2       /* Sabit adresli çalıştırılabilir dosya */
#define EM_X86_64   62
#define EM_AARCH64  183

#define PT_LOAD     1       /* Belleğe yüklenecek segment */

/* Dosyanın başındaki ELF başlığı */
typedef struct {
    uint8_t  e_ident[EI_NIDENT];
    uint16_t e_type;        /* ET_EXEC, ET_DYN ... */
    uint16_t e_machine;     /* Hedef mimari */
    uint32_t e_version;
    uint64_t e_entry;       /* Giriş noktasının adresi */
    uint64_t e_phoff;       /* Program başlıkları tablosunun dosyadaki konumu */
    uint64_t e_shoff;       /* Section başlıkları (yükleyici için gereksiz) */
    uint32_t e_flags;
    uint16_t e_ehsize;
    uint16_t e_phentsize;   /* Tek bir program başlığının boyutu */
    uint16_t e_phnum;       /* Program başlığı sayısı */
    uint16_t e_shentsize;
    uint16_t e_shnum;
    uint16_t e_shstrndx;
} Elf64_Ehdr;

/* Program başlığı: "dosyanın şu kısmını belleğin şu adresine koy" */
typedef struct {
    uint32_t p_type;        /* PT_LOAD vb. */
    uint32_t p_flags;       /* Okuma/yazma/çalıştırma izinleri */
    uint64_t p_offset;      /* Segmentin dosyadaki konumu */
    uint64_t p_vaddr;       /* Sanal adres */
    uint64_t p_paddr;       /* Fiziksel adres (yükleme adresi) */
    uint64_t p_filesz;      /* Dosyadaki boyut */
    uint64_t p_memsz;       /* Bellekteki boyut; fazlası (.bss) sıfırlanır */
    uint64_t p_align;
} Elf64_Phdr;

#endif /* BOOT_ELF_H */
