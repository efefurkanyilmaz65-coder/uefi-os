/*
 * linker.ld — x86_64 kernel'inin bellek yerleşimi.
 *
 * Kernel 1 MiB (0x100000) fiziksel adresine bağlanır. OVMF'nin memory
 * map'inde 0x100000-0x800000 arası boş (Conventional) RAM'dir; bootloader
 * burayı AllocateAddress ile ister. İleride kernel "higher half"e
 * (ör. 0xFFFFFFFF80000000) taşınabilir; o zaman sanal/fiziksel adresler ayrılır.
 */
OUTPUT_FORMAT(elf64-x86-64)
ENTRY(_start)

/* Program başlıkları (segmentler) ve izinleri: R=4, W=2, X=1.
 * Bootloader bunları PT_LOAD olarak görür ve kopyalar. */
PHDRS
{
    text   PT_LOAD FLAGS(5);   /* R-X: kod */
    rodata PT_LOAD FLAGS(4);   /* R--: sabit veriler */
    data   PT_LOAD FLAGS(6);   /* RW-: değişkenler + .bss */
}

SECTIONS
{
    . = 0x100000;
    __kernel_start = .;

    /* Giriş kodu en başta dursun (GDB'de/objdump'ta okunması kolay). */
    .text : { *(.text .text.*) __kernel_text_end = .; } :text

    /* Her segment ayrı 4 KiB sayfada başlar; ileride sayfa bazında
     * izin verirken (kod salt okunur, veri çalıştırılamaz) gerekli olacak. */
    . = ALIGN(4K);
    .rodata : {
        *(.rodata .rodata.*)
        /* SHELL_COMMAND kayıtları (shell.h): yan yana, ada göre sıralı bir dizi. */
        . = ALIGN(8);
        __shell_commands_start = .;
        KEEP(*(SORT(.shell_commands.*)))
        __shell_commands_end = .;
    } :rodata

    . = ALIGN(4K);
    /* Buradan __kernel_end'e kadar çekirdeğin DEĞİŞEBİLEN her şeyi: değişkenler ve
     * yığın. zaman komutu bu aralığı kopyalar (kernel/core/snapshot.c). */
    __data_start = .;
    .data : { *(.data .data.*) } :data
    /* .bss dosyada yer kaplamaz (p_filesz < p_memsz). boot/entry.asm onu
     * __bss_start..__bss_end arasında 8'er bayt sıfırlar; bu yüzden iki uç
     * da 8 bayt hizalı. */
    .bss  : {
        . = ALIGN(8);
        __bss_start = .;
        *(COMMON) *(.bss .bss.*)
        . = ALIGN(8);
        __bss_end = .;
    } :data

    . = ALIGN(4K);
    __kernel_end = .;
    /* Üstü UEFI'ye ait olabilir; bootloader yer bulamaz ve sistem açılmazdı. */
    ASSERT(__kernel_end <= 0x800000, "Cekirdek 8 MiB sinirini asti: ses/konus.wav cok uzun olabilir")

    /* Kernel'e gerekmeyen bölümleri at. (.debug_* bölümleri yüklenmez ama
     * dosyada kalır; GDB onları kullanır.) */
    /DISCARD/ : { *(.eh_frame*) *(.note .note.*) *(.comment) }
}
