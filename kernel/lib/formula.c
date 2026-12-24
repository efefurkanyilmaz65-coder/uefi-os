/*
 * formula.c — Formül derleyicisi (mimariden bağımsız; komutları jit.h yazar).
 *
 * "Özyinelemeli iniş": her öncelik düzeyi, kendinden sıkı bağlayan düzeyi çağırır.
 * Formül soldan sağa bir kez okunur ve okunurken kod üretilir; ara yapı yoktur.
 */
#include "formula.h"
#include <stddef.h>
#include "../demo/sin_table.h"

static const char *p;               /* Okunan yer */
static bool failed;
static int depth;                   /* Parantez derinliği: yığını taşırmayalım */

static int sine(int angle)
{
    /* Eksi açılar da doğru çalışsın diye & 255. Tablo 1536 adım = 256 x 6. */
    return sin_table[(angle & 255) * 6] >> 7;
}

static void expression(int level);

static void skip_spaces(void)
{
    while (*p == ' ')
        p++;
}

static bool accept(char c)
{
    skip_spaces();
    if (*p != c)
        return false;
    p++;
    return true;
}

static void expect(char c)
{
    if (!failed && !accept(c))
        failed = true;
}

/* Sayı, değişken, parantez, sin(...) ya da eksi işareti */
static void atom(void)
{
    skip_spaces();
    if (failed || ++depth > 40) {
        failed = true;
        return;
    }
    if (*p >= '0' && *p <= '9') {
        int32_t n = 0;
        while (*p >= '0' && *p <= '9' && n < 100000000)
            n = n * 10 + (*p++ - '0');
        jit_load_number(n);
    } else if (*p == 'x' || *p == 'y' || *p == 't') {
        jit_load_variable(*p++);
    } else if (*p == '(') {
        p++;
        expression(0);
        expect(')');
    } else if (*p == '-') {
        p++;
        atom();
        jit_negate();
    } else if (p[0] == 's' && p[1] == 'i' && p[2] == 'n') {
        p += 3;
        expect('(');
        expression(0);
        expect(')');
        jit_call(sine);
    } else {
        failed = true;
    }
    depth--;
}

/* Gevşek bağlayandan sıkıya. Aynı satırdakiler eşit, soldan sağa. */
static const char *const operators[] = { "|", "^", "&", "+-", "*/%" };
#define LEVELS 5

static void expression(int level)
{
    if (level == LEVELS) {
        atom();
        return;
    }
    expression(level + 1);
    while (!failed) {
        skip_spaces();
        const char *op = operators[level];
        while (*op && *op != *p)
            op++;
        if (*op == '\0')
            return;                 /* Bu düzeyin işleci değil: üsttekine bırak */
        p++;
        jit_push();
        expression(level + 1);
        jit_binary(*op);
    }
}

jit_function formula_compile(const char *text, struct jit_code *code, int *error_at)
{
    p = text;
    failed = false;
    depth = 0;
    jit_begin(code);
    expression(0);
    skip_spaces();
    *error_at = (int)(p - text);
    if (failed || *p != '\0')
        return NULL;
    return jit_end();
}
