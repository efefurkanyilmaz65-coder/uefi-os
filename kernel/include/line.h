/* line.h — UTF-8 satır düzenleyicisi. */
#ifndef KERNEL_LINE_H
#define KERNEL_LINE_H

#define LINE_CAPACITY 256  /* Sonlandırıcı '\0' dahil, bayt cinsinden. */

/* Klavye başlatıldıktan sonra çağır. Enter ile tamamlanan satırı döndürür.
 * Metin bir sonraki çağrıya kadar geçerlidir ve yerinde ayrıştırılabilir.
 * Geçmişte satırın ayrı bir kopyası tutulur. */
char *line_read(void);

#endif /* KERNEL_LINE_H */
