/* shell.h — Çekirdeğin komut satırı. */
#ifndef KERNEL_SHELL_H
#define KERNEL_SHELL_H

struct boot_info;

/* Klavye başlatıldıktan sonra satırları okur ve komutları çalıştırır. */
_Noreturn void shell_run(const struct boot_info *bi);

/* Ayrıştırılmış, boş olmayan bir satırı komut tablosundan çalıştırır. */
void shell_dispatch(const struct boot_info *bi, int argc, char **argv);

#endif /* KERNEL_SHELL_H */
