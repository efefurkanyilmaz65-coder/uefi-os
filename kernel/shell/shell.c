/* shell.c — Komut satırını sözcüklere ayırır ve komutu tablodan çağırır. */
#include <stdbool.h>
#include <stddef.h>
#include "shell.h"
#include "line.h"

/* En kısa sözcükler bir harf ve aralarında bir boşluk içerir. */
#define MAX_ARGS (LINE_CAPACITY / 2)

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

_Noreturn void shell_run(const struct boot_info *bi)
{
    char *argv[MAX_ARGS + 1];

    for (;;) {
        int argc = parse_args(line_read(), argv);
        if (argc > 0)
            shell_dispatch(bi, argc, argv);
    }
}
