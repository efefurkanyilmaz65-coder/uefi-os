/*
 * ui.h — Tam ekran gösterimlerin ortak çizim yardımcıları (kernel/demo/ui.c).
 *
 * Her şey önce demo_frame'e (RAM) çizilir, ui_present ile tek seferde ekrana gider;
 * böylece yarım çizilmiş kare görünmez. Renkler 0x00RRGGBB.
 */
#ifndef KERNEL_UI_H
#define KERNEL_UI_H

#include <stdbool.h>
#include <stdint.h>

/* Çizim alanı; ui_begin doldurur (en fazla DEMO_MAX_W x DEMO_MAX_H). */
extern int ui_w, ui_h;

/* Ekranı gösterime hazırlar. Ekran 1024x700'den küçükse uyarı yazıp false döner. */
bool ui_begin(void);
void ui_present(void);
void ui_end(void);              /* Metin konsolunu geri çizer */

void ui_clear(uint32_t color);
void ui_rect(int x, int y, int w, int h, uint32_t color);           /* Dolu */
void ui_frame(int x, int y, int w, int h, int thick, uint32_t color); /* Çerçeve */

/* UTF-8 metin; harfler scale kat büyütülür. Yazının bittiği x'i döndürür. */
int ui_text(int x, int y, int scale, uint32_t color, const char *text);
int ui_textf(int x, int y, int scale, uint32_t color, const char *fmt, ...)
    __attribute__((format(printf, 5, 6)));
int ui_text_width(int scale, const char *text);
void ui_text_center(int y, int scale, uint32_t color, const char *text);

/* a'dan b'ye renk geçişi, t: 0-256. */
uint32_t ui_mix(uint32_t a, uint32_t b, int t);

#endif /* KERNEL_UI_H */
