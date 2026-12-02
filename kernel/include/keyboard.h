/*
 * keyboard.h — Mimariden bağımsız klavye katmanı.
 *
 * Donanımdan (arch_kbd_poll) gelen ham tuş kodlarını burada işliyoruz.
 * Şimdilik sadece kodları ekrana basan bir test var. Sonraki adımlarda
 * Türkçe Q düzeni, Shift/Caps Lock ve satır düzenleyici buraya eklenecek.
 */
#ifndef KERNEL_KEYBOARD_H
#define KERNEL_KEYBOARD_H

/* Klavyeyi hazırlar, sonra her tuşa basma ve bırakmada kodunu ekrana basar.
 * Geri dönmez. */
_Noreturn void keyboard_scancode_test(void);

#endif /* KERNEL_KEYBOARD_H */
