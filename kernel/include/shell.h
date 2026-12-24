/* shell.h — Çekirdeğin komut satırı. */
#ifndef KERNEL_SHELL_H
#define KERNEL_SHELL_H

struct boot_info;

/* Komut işleyicisine verilenler: argv[0] komutun adı, argv[argc] NULL. */
struct command_args {
    const struct boot_info *bi;
    int argc;
    char *const *argv;
};

struct shell_command {
    const char *name;
    void (*run)(const struct command_args *args);
    const char *help;
};

/*
 * Bir komutu KENDİ dosyasından komut satırına ekler; commands.c değişmez:
 *
 *     static void command_saat(const struct command_args *args) { ... }
 *     SHELL_COMMAND(saat, "saat", command_saat, "Analog saati gösterir.");
 *
 * Kayıtlar .shell_commands bölümüne konur, linker.ld bunları yan yana dizer;
 * komut satırı da bir dizi gibi dolaşır. Böylece iki kişi aynı anda yeni komut
 * eklerken aynı satırlara dokunmaz (Linux'un initcall'ları da böyle çalışır).
 * id: C'de geçerli, tekil bir ad (Türkçe harfsiz); name: ekranda yazılan ad.
 */
#define SHELL_COMMAND(id, name, run, help)                                   \
    static const struct shell_command shell_command_##id                     \
    __attribute__((used, section(".shell_commands." #id), aligned(8))) =     \
        { name, run, help }

/* Klavye başlatıldıktan sonra satırları okur ve komutları çalıştırır. */
_Noreturn void shell_run(const struct boot_info *bi);

/* Adı verilen komutu bulur; yoksa NULL. */
const struct shell_command *shell_find(const char *name);

/* Ayrıştırılmış, boş olmayan bir satırı komut tablosundan çalıştırır. */
void shell_dispatch(const struct boot_info *bi, int argc, char **argv);

#endif /* KERNEL_SHELL_H */
