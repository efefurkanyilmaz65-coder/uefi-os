/*
 * selftest.c — Kernel kütüphanesinin açılışta kendini sınaması.
 *
 * libc yok; string ve printf fonksiyonlarını kendimiz yazdık. Hatalı bir
 * kprintf ileride her debug çıktısını yanıltıcı yapar; bu yüzden beklenen
 * çıktıları (C standardının / glibc'nin verdiği sonuçlar) burada sınıyoruz.
 */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "selftest.h"
#include "kprintf.h"
#include "step.h"
#include "timer.h"
#include "utf8.h"
#include "font.h"
#include "formula.h"
#include "keyboard.h"
#include "arch.h"
#include "ksym.h"

static int total, failed;

static void check(int ok, const char *what, const char *got, const char *expected)
{
    total++;
    if (ok)
        return;
    failed++;
    kprintf("  BASARISIZ: %s\n    beklenen: \"%s\"\n    gelen   : \"%s\"\n",
            what, expected, got);
}

/* ksnprintf çıktısını beklenen metinle karşılaştırır. #__VA_ARGS__ format
 * ifadesini metne çevirir; hata mesajında hangi testin bozulduğu görünür. */
#define CHECK_FMT(expected, ...)                                       \
    do {                                                               \
        char buf_[96];                                                 \
        ksnprintf(buf_, sizeof(buf_), __VA_ARGS__);                    \
        check(strcmp(buf_, expected) == 0, #__VA_ARGS__, buf_, expected); \
    } while (0)

#define CHECK(cond) check((cond), #cond, "yanlis", "dogru")

static void test_kprintf(void)
{
    CHECK_FMT("0", "%d", 0);
    CHECK_FMT("-42", "%d", -42);
    CHECK_FMT("2147483647", "%i", INT32_MAX);
    CHECK_FMT("-9223372036854775808", "%lld", (long long)INT64_MIN);
    CHECK_FMT("18446744073709551615", "%llu", (unsigned long long)UINT64_MAX);
    CHECK_FMT("4294967295", "%u", 4294967295u);
    CHECK_FMT("deadbeef", "%x", 0xdeadbeefu);
    CHECK_FMT("DEADBEEF", "%X", 0xdeadbeefu);
    CHECK_FMT("ffffffffffffffff", "%lx", (unsigned long)UINT64_MAX);
    CHECK_FMT("0xff", "%#x", 255u);
    CHECK_FMT("0", "%#x", 0u);
    CHECK_FMT("10", "%o", 8u);
    CHECK_FMT("010", "%#o", 8u);
    CHECK_FMT("00010", "%#.5o", 8u);
    CHECK_FMT("-1", "%hhd", (signed char)-1);
    CHECK_FMT("255", "%hhu", (unsigned char)255);
    CHECK_FMT("65535", "%hu", (unsigned short)65535);
    CHECK_FMT("123", "%zu", (size_t)123);

    /* Genişlik, hizalama, dolgu, hassasiyet */
    CHECK_FMT("00001234", "%08x", 0x1234u);
    CHECK_FMT("42   |", "%-5d|", 42);
    CHECK_FMT("  -42", "%5d", -42);
    CHECK_FMT("-0042", "%05d", -42);
    CHECK_FMT("0x00ff", "%#06x", 255u);
    CHECK_FMT("007", "%.3d", 7);
    CHECK_FMT("  007", "%5.3d", 7);
    CHECK_FMT("", "%.0d", 0);
    CHECK_FMT("   42", "%*d", 5, 42);
    CHECK_FMT("42   |", "%*d|", -5, 42);

    /* Metin ve karakter */
    CHECK_FMT("abc", "%s", "abc");
    CHECK_FMT("  abc", "%5s", "abc");
    CHECK_FMT("abc  |", "%-5s|", "abc");
    CHECK_FMT("ab", "%.2s", "abc");
    /* NULL'u volatile değişkenden veriyoruz: standart printf'te %s'e NULL
     * tanımsızdır ve gcc derleme anında uyarır; bizim kprintf "(null)" yazar. */
    const char *volatile null_str = NULL;
    CHECK_FMT("(null)", "%s", null_str);
    CHECK_FMT("Z", "%c", 'Z');
    CHECK_FMT("  Z", "%3c", 'Z');
    CHECK_FMT("100%", "%d%%", 100);
    CHECK_FMT("0x0000000000001000", "%p", (void *)0x1000);
    CHECK_FMT("0x0000000000000000", "%p", (void *)0);

    /* Kesme: tampon küçükse sonlandırılmalı, dönüş gereken uzunluk olmalı. */
    char small[5];
    int n = ksnprintf(small, sizeof(small), "%s", "abcdefgh");
    check(strcmp(small, "abcd") == 0, "kesme: ksnprintf(small, 5, \"abcdefgh\")", small, "abcd");
    CHECK(n == 8);
}

static void test_string(void)
{
    char buf[16];

    CHECK(strlen("") == 0);
    CHECK(strlen("merhaba") == 7);
    CHECK(strnlen("merhaba", 3) == 3);
    CHECK(strcmp("abc", "abc") == 0);
    CHECK(strcmp("abc", "abd") < 0);
    CHECK(strcmp("abd", "abc") > 0);
    CHECK(strcmp("ab", "abc") < 0);
    CHECK(strcmp("\x80", "a") > 0);   /* unsigned karşılaştırma */
    CHECK(strncmp("abcX", "abcY", 3) == 0);
    CHECK(strncmp("abcX", "abcY", 4) < 0);

    CHECK(memcmp("abc", "abc", 3) == 0);
    CHECK(memcmp("\x01", "\xff", 1) < 0);

    memset(buf, 'x', sizeof(buf));
    CHECK(buf[0] == 'x' && buf[15] == 'x');

    /* memmove çakışan bölgeler: ileri ve geri */
    strlcpy(buf, "0123456789", sizeof(buf));
    memmove(buf + 2, buf, 5);
    check(strcmp(buf, "0101234789") == 0, "memmove ileri cakisma", buf, "0101234789");
    strlcpy(buf, "0123456789", sizeof(buf));
    memmove(buf, buf + 2, 5);
    check(strcmp(buf, "2345656789") == 0, "memmove geri cakisma", buf, "2345656789");

    /* strlcpy kesme */
    CHECK(strlcpy(buf, "uzun bir metin", 5) == 14);
    check(strcmp(buf, "uzun") == 0, "strlcpy kesme", buf, "uzun");
}

/* Baytları çözücüden geçirir, çıkan kod noktalarını out'a yazar; sayısını döner. */
static int decode(const char *bytes, uint32_t *out, int max)
{
    struct utf8_decoder d = { 0 };
    int n = 0;
    for (const char *p = bytes; *p; p++) {
        uint32_t cps[2];
        int k = utf8_feed(&d, (uint8_t)*p, cps);
        for (int i = 0; i < k && n < max; i++)
            out[n++] = cps[i];
    }
    return n;
}

static void test_utf8(void)
{
    uint32_t cp[8];

    CHECK(decode("A", cp, 8) == 1 && cp[0] == 'A');
    CHECK(decode("\xC5\x9F", cp, 8) == 1 && cp[0] == 0x015F);          /* ş */
    CHECK(decode("\xC4\xB0", cp, 8) == 1 && cp[0] == 0x0130);          /* İ */
    CHECK(decode("\xE2\x82\xAC", cp, 8) == 1 && cp[0] == 0x20AC);      /* € */
    CHECK(decode("\xF0\x9F\x98\x80", cp, 8) == 1 && cp[0] == 0x1F600); /* 4 bayt */
    /* Kaynak koddaki UTF-8 metin de aynı sonucu vermeli */
    CHECK(decode("ğ", cp, 8) == 1 && cp[0] == 0x011F);
    /* Hatalı diziler U+FFFD olmalı */
    CHECK(decode("\x80", cp, 8) == 1 && cp[0] == UTF8_REPLACEMENT);      /* yalnız devam baytı */
    CHECK(decode("\xC0\x80", cp, 8) == 1 && cp[0] == UTF8_REPLACEMENT); /* overlong */
    CHECK(decode("\xED\xA0\x80", cp, 8) == 1 && cp[0] == UTF8_REPLACEMENT); /* surrogate */
    /* Yarım dizinin ardından ASCII: önce U+FFFD, sonra harf kaybolmamalı */
    CHECK(decode("\xC5" "A", cp, 8) == 2 && cp[0] == UTF8_REPLACEMENT && cp[1] == 'A');
}

/* font_load'dan sonra anlamlı; font yüklenmemişse atlanır. */
static void test_font(void)
{
    if (font_width() == 0)
        return;
    CHECK(font_has('A'));
    CHECK(font_has(' '));
    CHECK(font_glyph_index('A') != font_glyph_index('B'));
    /* Türkçe harflerin hepsi fontta olmalı (Lat15 bunu sağlıyor) */
    const char *tr = "çÇğĞıİöÖşŞüÜ";
    uint32_t cps[16];
    int n = decode(tr, cps, 16);
    CHECK(n == 12);
    for (int i = 0; i < n; i++)
        check(font_has(cps[i]), "Turkce harf fontta", "yok", "var");
    /* Fontta olmayan bir karakter yedek glife düşmeli, çökmemeli */
    CHECK(!font_has(0x1F600));
    CHECK(font_glyph_bitmap(font_glyph_index(0x1F600)) != NULL);
}

/* Klavye kuyruğu: sıra korunuyor mu, dolunca taşıyor mu? Donanıma dokunmaz;
 * test bitince kuyruk boş bırakılır (keyboard_init sayaçları da sıfırlar). */
static void test_keyboard_queue(void)
{
    uint8_t sc = 0;
    uint32_t dropped_before = keyboard_dropped();

    CHECK(!keyboard_pop_scancode(&sc));                 /* Başta boş */

    keyboard_push_scancode(0x1E);
    keyboard_push_scancode(0xE0);
    keyboard_push_scancode(0x48);
    CHECK(keyboard_pop_scancode(&sc) && sc == 0x1E);    /* İlk giren ilk çıkar */
    CHECK(keyboard_pop_scancode(&sc) && sc == 0xE0);
    CHECK(keyboard_pop_scancode(&sc) && sc == 0x48);
    CHECK(!keyboard_pop_scancode(&sc));                 /* Yine boş */

    /* 200 bayt it: kuyruk 128'de dolar, kalan 72'si atılmalı. */
    for (int i = 0; i < 200; i++)
        keyboard_push_scancode((uint8_t)i);
    CHECK(keyboard_dropped() - dropped_before == 72);
    int n = 0;
    bool in_order = true;
    while (keyboard_pop_scancode(&sc)) {
        if (sc != (uint8_t)n)
            in_order = false;
        n++;
    }
    CHECK(n == 128 && in_order);
}

/* İstisna altyapısı: int3 yakalanıp kaldığı yerden devam edilebiliyor mu?
 * Sembol tablosu: bilinen bir fonksiyonun adresi doğru ada çözülüyor mu? */
static void test_cpu(void)
{
    uint32_t before = arch_breakpoint_count();
    arch_breakpoint();                       /* Dönmezse test zaten burada takılır */
    CHECK(arch_breakpoint_count() == before + 1);
    arch_breakpoint();
    CHECK(arch_breakpoint_count() == before + 2);

    CHECK(arch_irq_selftest());

    uint64_t off = 99;
    const char *name = ksym_lookup((uint64_t)(uintptr_t)selftest_run, &off);
    CHECK(name != NULL && strcmp(name, "selftest_run") == 0 && off == 0);
    name = ksym_lookup((uint64_t)(uintptr_t)selftest_run + 5, &off);
    CHECK(name != NULL && strcmp(name, "selftest_run") == 0 && off == 5);
    CHECK(ksym_lookup(0x1000, &off) == NULL);   /* Çekirdeğin dışı */
}

/* Tek adım: 22 komutluk fonksiyonda on_step tam 23 kez çağrılmalı. */
static int steps_seen;
static bool count_step(const struct step_state *s)
{
    (void)s;
    steps_seen++;
    return true;
}

static void test_step(void)
{
    steps_seen = 0;
    step_run(step_sample, NULL, count_step);
    CHECK(steps_seen == STEP_SAMPLE_COUNT + 1);
}

/* Formül derleyicisi: üretilen makine kodu, C'nin hesabıyla aynı sonucu veriyor mu? */
static int formula(const char *text)
{
    static struct jit_code code;
    int error_at;
    jit_function f = formula_compile(text, &code, &error_at);
    return f ? f(10, 6, 2) : -999999;       /* x = 10, y = 6, t = 2 */
}

static void test_formula(void)
{
    CHECK(formula("1+2*3") == 7);
    CHECK(formula("(1+2)*3") == 9);
    CHECK(formula("20-5-3") == 12);                     /* Soldan sağa */
    CHECK(formula("x*x-y/4%5+t") == 101);
    CHECK(formula("x^y&t|16") == ((10 ^ (6 & 2)) | 16));
    CHECK(formula("-x*(y-t)") == -40);
    CHECK(formula("-7/2") == -3 && formula("-7%4") == -3);
    CHECK(formula("x/0") == 0 && formula("x%(y-6)") == 0);
    CHECK(formula("sin(64)") == 128 && formula("sin(0-64)") == -128 && formula("sin(128)") == 0);
    CHECK(formula("1+") == -999999 && formula("(x") == -999999 && formula("x y") == -999999);
}

/* Zamanlayıcı: 50 ms'lik uyku, TSC ile ölçülünce de en az 50 ms mi? */
static void test_timer(void)
{
    if (timer_hz() == 0)
        return;                     /* Bu bilgisayarda PIT yok: yoklamayla devam */
    uint64_t per_ms = arch_cycles_per_second() / 1000;
    uint64_t start = arch_cycles();
    timer_sleep_ms(50);
    uint64_t ms = (arch_cycles() - start) / per_ms;
    CHECK(ms >= 49 && ms < 500);    /* Üst sınır bol: sanal makine duraklayabilir */
}

bool selftest_run(void)
{
    total = failed = 0;
    test_kprintf();
    test_string();
    test_utf8();
    test_font();
    test_keyboard_queue();
    test_cpu();
    test_timer();
    test_step();
    test_formula();
    kprintf("selftest: %d/%d basarili\n", total - failed, total);
    return failed == 0;
}
