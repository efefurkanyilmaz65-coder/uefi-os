/* shell.c — Komut satırını sözcüklere ayırır ve komutu tablodan çağırır. */
#include <stdbool.h>
#include "shell.h"
#include "kprintf.h"
#include "line.h"
#include "string.h"

/* En kısa sözcükler bir harf ve aralarında bir boşluk içerir. */
#define MAX_ARGS (LINE_CAPACITY / 2)

struct shell_command {
    const char *name;
    void (*run)(int argc, char **argv);
    const char *help;
};

static void command_help(int argc, char **argv);

static const struct shell_command commands[] = {
    { "help", command_help, "Kullanılabilir komutları gösterir." },
};
static const char unknown_command[] = "Komut bulunamadı. help yazın.\n";

static bool is_separator(char byte)
{
    return byte == ' ' || byte == '\t';
}

/* Yalnızca ASCII boşluk ve sekme ayırıcıdır, UTF-8 sözcükler olduğu gibi kalır. */
static int parse_args(char *line, char **argv)
{
    int argc = 0;
    while (*line) {
        while (is_separator(*line))
            line++;
        if (*line == '\0')
            break;

        argv[argc++] = line;
        while (*line && !is_separator(*line))
            line++;
        if (*line)
            *line++ = '\0';
    }
    argv[argc] = NULL;
    return argc;
}

static const struct shell_command *find_command(const char *name)
{
    for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); i++)
        if (strcmp(name, commands[i].name) == 0)
            return &commands[i];
    return NULL;
}

static void command_help(int argc, char **argv)
{
    if (argc == 1) {
        for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); i++)
            kprintf("%s - %s\n", commands[i].name, commands[i].help);
    } else if (argc == 2) {
        const struct shell_command *command = find_command(argv[1]);
        if (command)
            kprintf("%s - %s\n", command->name, command->help);
        else
            kprintf("%s", unknown_command);
    } else {
        kprintf("Kullanım: help [komut]\n");
    }
}

_Noreturn void shell_run(void)
{
    char *argv[MAX_ARGS + 1];

    for (;;) {
        int argc = parse_args(line_read(), argv);
        if (argc == 0)
            continue;

        const struct shell_command *command = find_command(argv[0]);
        if (command)
            command->run(argc, argv);
        else
            kprintf("%s", unknown_command);
    }
}
