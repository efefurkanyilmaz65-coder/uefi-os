/*
 * fbcon.h — Framebuffer metin konsolu.
 *
 * Ekranı (genişlik / font genişliği) x (yükseklik / font yüksekliği)
 * hücrelik bir ızgara olarak kullanır. Desteklenenler:
 *   - UTF-8 metin (Türkçe harfler fontta varsa)
 *   - \n \r \t \b, satır sonunda kaydırma
 *   - ANSI renk kodları (SGR): \033[0m sıfırla, \033[1m parlak,
 *     \033[30-37m / \033[90-97m yazı rengi, \033[40-47m / \033[100-107m zemin,
 *     \033[39m / \033[49m varsayılan renk.
 *   - \033[2J ekranı temizler, \033[H yazma konumunu sol üste alır.
 * Bu ANSI kodları seri terminalde de çalışır.
 */
#ifndef KERNEL_FBCON_H
#define KERNEL_FBCON_H

#include <stdbool.h>
#include <stdint.h>

/* Renk kısaltmaları (kprintf metinlerinde birleştirerek kullanmak için) */
#define ANSI_RESET   "\033[0m"
#define ANSI_BOLD    "\033[1m"
#define ANSI_RED     "\033[31m"
#define ANSI_GREEN   "\033[32m"
#define ANSI_YELLOW  "\033[33m"
#define ANSI_BLUE    "\033[34m"
#define ANSI_MAGENTA "\033[35m"
#define ANSI_CYAN    "\033[36m"
#define ANSI_WHITE   "\033[97m"
#define ANSI_CLEAR   "\033[2J\033[H"

/* fb_init ve font_load'dan sonra çağrılır; ekranı temizler. */
bool fbcon_init(void);

/* Konsola bir bayt verir (console.c çağırır). */
void fbcon_putc(char c);

/* Bütün hücreleri yeniden çizer. Ekranı başka bir şey (ör. grafik demosu)
 * kullandıktan sonra yazı konsolunu geri getirmek için. */
void fbcon_redraw(void);

/* Yanıp sönen imleç. Yalnızca satır düzenleyici girdi beklerken görünür; komutlar
 * çalışırken gizlidir, böylece grafik gösterimlerinin üstüne çizilmez. */
void fbcon_cursor_show(void);
void fbcon_cursor_hide(void);

/* İmlecin durumunu değiştirir. Zamanlayıcı kesmesi yarım saniyede bir çağırır. */
void fbcon_cursor_blink(void);

/* Konsolun o anki görüntüsünü w x h'lik bir resme küçültür (0x00RRGGBB). */
void fbcon_thumbnail(uint32_t *out, uint32_t w, uint32_t h);

uint32_t fbcon_cols(void);
uint32_t fbcon_rows(void);

#endif /* KERNEL_FBCON_H */
