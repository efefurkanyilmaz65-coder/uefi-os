/* commands.c — Komut işleyicileri ve yardım metinlerinin ortak tablosu. */
#include "shell.h"
#include "arch.h"
#include "boot_memory.h"
#include "demo.h"
#include "fbcon.h"
#include "kprintf.h"
#include "string.h"
#include "timer.h"

static void command_help(const struct command_args *args);

static bool require_no_args(const struct command_args *args)
{
    if (args->argc == 1)
        return true;
    kprintf("Kullanım: %s\n", args->argv[0]);
    return false;
}

static void command_clear(const struct command_args *args)
{
    if (require_no_args(args))
        kprintf(ANSI_CLEAR);
}

static void command_echo(const struct command_args *args)
{
    for (int i = 1; i < args->argc; i++)
        kprintf("%s%s", i == 1 ? "" : " ", args->argv[i]);
    kprintf("\n");
}

static void command_about(const struct command_args *args)
{
    if (require_no_args(args)) {
        kprintf("UEFI OS — 64 bit, sıfırdan yazılan bir işletim sistemi.\n"
                "Erzurum Teknik Üniversitesi, BMU407 Bitirme Projesi.\n");
    }
}

static void command_mem(const struct command_args *args)
{
    if (require_no_args(args))
        boot_memory_print(args->bi, false);
}

static void command_uptime(const struct command_args *args)
{
    if (!require_no_args(args))
        return;
    if (timer_hz() == 0) {
        kprintf("zamanlayıcı yok\n");
        return;
    }

    uint64_t ms = timer_uptime_ms();
    kprintf("Çalışma süresi: %llu.%03u saniye\n",
            (unsigned long long)(ms / 1000), (unsigned)(ms % 1000));
}

static void command_reboot(const struct command_args *args)
{
    if (require_no_args(args))
        arch_reboot();
}

static void command_tarih(const struct command_args *args)
{
    if (!require_no_args(args))
        return;

    struct arch_datetime now;
    if (!arch_rtc_read(&now)) {
        kprintf("Tarih ve saat okunamadı.\n");
        return;
    }

    kprintf("%02u.%02u.%04u %02u:%02u:%02u\n",
            (unsigned)now.day, (unsigned)now.month, (unsigned)now.year,
            (unsigned)now.hour, (unsigned)now.minute, (unsigned)now.second);
}

static void command_color(const struct command_args *args)
{
    static const struct {
        const char *tr;
        const char *en;
        unsigned sgr;
    } colors[] = {
        { "siyah",      "black",   30 },
        { "kırmızı",    "red",     31 },
        { "yeşil",      "green",   32 },
        { "sarı",       "yellow",  33 },
        { "mavi",       "blue",    34 },
        { "mor",        "magenta", 35 },
        { "camgöbeği",  "cyan",    36 },
        { "beyaz",      "white",   37 },
        { "varsayılan", "default", 39 },
    };

    if (args->argc == 2) {
        for (size_t i = 0; i < sizeof(colors) / sizeof(colors[0]); i++) {
            if (strcmp(args->argv[1], colors[i].tr) == 0 ||
                strcmp(args->argv[1], colors[i].en) == 0) {
                kprintf("\033[%um", colors[i].sgr);
                return;
            }
        }
    }
    kprintf("Kullanım: color <siyah|kırmızı|yeşil|sarı|mavi|mor|camgöbeği|beyaz|varsayılan>\n");
}

static void command_kar(const struct command_args *args)
{
    if (require_no_args(args))
        snowflake_demo();
}

static void command_piyano(const struct command_args *args)
{
    if (require_no_args(args))
        piano_demo();
}

static void command_oyun(const struct command_args *args)
{
    if (require_no_args(args))
        bughunt_demo();
}

static void command_crash(const struct command_args *args)
{
    if (args->argc == 2) {
        const char *kind = args->argv[1];
        if (strcmp(kind, "div0") == 0) {
            arch_crash_test("de");  /* Komut adı div0, E3'teki istisna adı DE. */
            return;
        }
        if (strcmp(kind, "ud") == 0 || strcmp(kind, "pf") == 0) {
            arch_crash_test(kind);
            return;
        }
    }
    kprintf("Kullanım: crash <div0|ud|pf>\n");
}

static const struct shell_command commands[] = {
    { "help",   command_help,   "Kullanılabilir komutları gösterir." },
    { "clear",  command_clear,  "Konsol ekranını temizler." },
    { "echo",   command_echo,   "Argümanları ekrana yazar." },
    { "about",  command_about,  "UEFI OS hakkında bilgi verir." },
    { "mem",    command_mem,    "Önyükleme bellek özetini gösterir." },
    { "uptime", command_uptime, "Çalışma süresini gösterir." },
    { "tarih",  command_tarih,  "Donanım saatinden tarih ve saati gösterir." },
    { "reboot", command_reboot, "Sistemi yeniden başlatır." },
    { "color",  command_color,  "color <renk> ile yazı rengini değiştirir." },
    { "crash",  command_crash,  "crash <div0|ud|pf> ile istisna ekranını gösterir." },
    { "kar",    command_kar,    "Dönen 3D kar tanesini açar (Esc ile döner)." },
    { "oyun",   command_oyun,   "Böcek Avı: WASD ile yürü, oklarla ateş et (Esc ile döner)." },
    { "piyano", command_piyano, "PIT ve PC hoparlörüyle piyano; frekansı geri ölçer (Esc ile döner)." },
};
static const char unknown_command[] = "Komut bulunamadı. help yazın.\n";

/* SHELL_COMMAND ile başka dosyalardan eklenen komutlar (sınırlar linker.ld'de). */
extern const struct shell_command __shell_commands_start[], __shell_commands_end[];

static const struct shell_command *find_command(const char *name)
{
    for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); i++)
        if (strcmp(name, commands[i].name) == 0)
            return &commands[i];
    for (const struct shell_command *c = __shell_commands_start; c < __shell_commands_end; c++)
        if (strcmp(name, c->name) == 0)
            return c;
    return NULL;
}

static void command_help(const struct command_args *args)
{
    if (args->argc == 1) {
        for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); i++)
            kprintf("%s - %s\n", commands[i].name, commands[i].help);
        for (const struct shell_command *c = __shell_commands_start; c < __shell_commands_end; c++)
            kprintf("%s - %s\n", c->name, c->help);
    } else if (args->argc == 2) {
        const struct shell_command *command = find_command(args->argv[1]);
        if (command)
            kprintf("%s - %s\n", command->name, command->help);
        else
            kprintf("%s", unknown_command);
    } else {
        kprintf("Kullanım: help [komut]\n");
    }
}

void shell_dispatch(const struct boot_info *bi, int argc, char **argv)
{
    const struct shell_command *command = find_command(argv[0]);
    if (command)
        command->run(&(struct command_args){ .bi = bi, .argc = argc, .argv = argv });
    else
        kprintf("%s", unknown_command);
}
