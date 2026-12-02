/*
 * font_data.c — PSF font dosyasını kernel imajına gömer.
 *
 * Henüz dosya sistemi yok; font, derleme anında doğrudan kernel'in
 * .rodata bölümüne kopyalanır. GNU as'in .incbin direktifi bir dosyanın
 * baytlarını olduğu gibi koyar (x86_64'te de aarch64'te de çalışır).
 * FONT_FILE, Makefile'dan -D ile gelir (açılmış .psf dosyasının yolu).
 * Başına/sonuna konan etiketler, C'den dizinin sınırları olarak görünür.
 */
#include "font.h"

#ifndef FONT_FILE
#error "FONT_FILE tanimli degil (Makefile -DFONT_FILE=... vermeli)"
#endif

__asm__(
    ".section .rodata\n"
    ".balign 16\n"
    ".global font_psf_start\n"
    "font_psf_start:\n"
    ".incbin \"" FONT_FILE "\"\n"
    ".global font_psf_end\n"
    "font_psf_end:\n"
    ".previous\n");
