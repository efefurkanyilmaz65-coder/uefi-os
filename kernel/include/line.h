/* line.h — UTF-8 satır düzenleyicisi. */
#ifndef KERNEL_LINE_H
#define KERNEL_LINE_H

/* Klavye başlatıldıktan sonra çağır. Enter ile tamamlanan satırı döndürür.
 * Metin, sonraki line_read çağrısına kadar geçerlidir. */
const char *line_read(void);

#endif /* KERNEL_LINE_H */
