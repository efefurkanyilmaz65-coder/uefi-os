/*
 * kprintf.c — printf ailesinin kernel sürümü (mimariden bağımsız).
 *
 * Tasarım: Tüm format işini tek bir çekirdek fonksiyon (format) yapar ve
 * her karakteri bir "çıkış" fonksiyonuna verir. kprintf bu çıkışı konsola,
 * ksnprintf bir tampona bağlar. Böylece format kodu tek yerde kalır.
 */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "kprintf.h"
#include "console.h"

/* Çıkış fonksiyonu: bir karakter alır; ctx, çıkışa özel durumdur. */
typedef void (*out_fn)(char c, void *ctx);

/* Bir format belirtecinin ayrıştırılmış hali */
struct spec {
    bool left;          /* '-' : sola yasla (sağa boşluk) */
    bool zero;          /* '0' : sayıları sıfırla doldur */
    bool alt;           /* '#' : 0x / 0 öneki */
    bool ptr;           /* %p : değerden bağımsız her zaman 0x öneki */
    int width;          /* En az bu kadar karakter */
    int precision;      /* Sayılarda en az basamak, metinde en fazla karakter; -1 = yok */
};

/* Çıkışa yazar ve yazılan karakterleri sayar. */
struct writer {
    out_fn out;
    void *ctx;
    int count;
};

static void put(struct writer *w, char c)
{
    w->out(c, w->ctx);
    w->count++;
}

static void put_repeat(struct writer *w, char c, int n)
{
    while (n-- > 0)
        put(w, c);
}

/* Metni genişlik/hassasiyet kurallarıyla yazar (%s ve %c için). */
static void put_string(struct writer *w, const char *s, const struct spec *sp)
{
    if (s == NULL)
        s = "(null)";
    int len = (int)(sp->precision >= 0 ? strnlen(s, (size_t)sp->precision) : strlen(s));

    if (!sp->left)
        put_repeat(w, ' ', sp->width - len);
    for (int i = 0; i < len; i++)
        put(w, s[i]);
    if (sp->left)
        put_repeat(w, ' ', sp->width - len);
}

/*
 * Bir sayıyı yazar. Ortaya çıkan düzen:
 *   [boşluklar][işaret/önek][sıfırlar][basamaklar][sağ boşluklar]
 * negative: değer negatif mi (mag mutlak değeri tutar).
 */
static void put_number(struct writer *w, uint64_t mag, bool negative, unsigned base,
                       bool upper, const struct spec *sp)
{
    const char *digits_set = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    char digits[22];  /* 64 bitin sekizlik gösterimi en fazla 22 basamak */
    int n = 0;

    /* Basamakları tersten üret (en düşük basamak önce). C standardı gereği
     * değer 0 ve hassasiyet 0 ise hiç basamak yazılmaz. */
    if (!(mag == 0 && sp->precision == 0)) {
        do {
            digits[n++] = digits_set[mag % base];
            mag /= base;
        } while (mag != 0);
    }

    /* Hassasiyet: en az bu kadar basamak (başa sıfır eklenir). */
    int zeros = sp->precision > n ? sp->precision - n : 0;

    const char *prefix = "";
    if (negative)
        prefix = "-";
    else if (sp->ptr || (sp->alt && base == 16 && !(n == 0 || (n == 1 && digits[0] == '0'))))
        prefix = upper ? "0X" : "0x";  /* %#x: değer 0 ise önek yok (C kuralı) */
    else if (sp->alt && base == 8 && zeros == 0 && (n == 0 || digits[n - 1] != '0'))
        prefix = "0";                  /* %#o: ilk basamak zaten 0 değilse */
    int prefix_len = (int)strlen(prefix);

    int total = prefix_len + zeros + n;

    /* '0' bayrağı: genişliği boşluk yerine sıfırla doldur (önekten SONRA).
     * Hassasiyet verilmişse veya sola yaslıysa '0' yok sayılır (C kuralı). */
    if (sp->zero && !sp->left && sp->precision < 0 && sp->width > total) {
        zeros += sp->width - total;
        total = sp->width;
    }

    if (!sp->left)
        put_repeat(w, ' ', sp->width - total);
    for (int i = 0; i < prefix_len; i++)
        put(w, prefix[i]);
    put_repeat(w, '0', zeros);
    while (n > 0)
        put(w, digits[--n]);
    if (sp->left)
        put_repeat(w, ' ', sp->width - total);
}

/* Format metnindeki ondalık sayıyı okur ve işaretçiyi ilerletir. */
static int parse_int(const char **p)
{
    int v = 0;
    while (**p >= '0' && **p <= '9') {
        v = v * 10 + (**p - '0');
        (*p)++;
    }
    return v;
}

/* Uzunluk değiştiricileri */
enum length { LEN_INT, LEN_CHAR, LEN_SHORT, LEN_LONG, LEN_LLONG, LEN_SIZE };

static int format(out_fn out, void *ctx, const char *fmt, va_list ap)
{
    struct writer w = { out, ctx, 0 };

    for (const char *p = fmt; *p; p++) {
        if (*p != '%') {
            put(&w, *p);
            continue;
        }
        const char *start = p++;  /* Bilinmeyen dönüşümde olduğu gibi yazmak için */

        /* 1) Bayraklar */
        struct spec sp = { .precision = -1 };
        for (;; p++) {
            if (*p == '-')      sp.left = true;
            else if (*p == '0') sp.zero = true;
            else if (*p == '#') sp.alt = true;
            else break;
        }

        /* 2) Genişlik: sayı ya da '*' (argümandan). Negatif genişlik = '-' bayrağı. */
        if (*p == '*') {
            sp.width = va_arg(ap, int);
            if (sp.width < 0) {
                sp.left = true;
                sp.width = -sp.width;
            }
            p++;
        } else {
            sp.width = parse_int(&p);
        }

        /* 3) Hassasiyet: '.' + sayı ya da '*'. Negatif hassasiyet = verilmemiş. */
        if (*p == '.') {
            p++;
            if (*p == '*') {
                sp.precision = va_arg(ap, int);
                if (sp.precision < 0)
                    sp.precision = -1;
                p++;
            } else {
                sp.precision = parse_int(&p);
            }
        }

        /* 4) Uzunluk */
        enum length len = LEN_INT;
        if (*p == 'h') {
            len = LEN_SHORT;
            if (*++p == 'h') { len = LEN_CHAR; p++; }
        } else if (*p == 'l') {
            len = LEN_LONG;
            if (*++p == 'l') { len = LEN_LLONG; p++; }
        } else if (*p == 'z') {
            len = LEN_SIZE;
            p++;
        }

        /* 5) Dönüşüm. Küçük tipler (char, short) va_arg'da int olarak gelir
         * (C'nin "default argument promotion" kuralı), sonra daraltılır. */
        switch (*p) {
        case 'd':
        case 'i': {
            int64_t v;
            switch (len) {
            case LEN_CHAR:  v = (signed char)va_arg(ap, int); break;
            case LEN_SHORT: v = (short)va_arg(ap, int); break;
            case LEN_LONG:  v = va_arg(ap, long); break;
            case LEN_LLONG: v = va_arg(ap, long long); break;
            case LEN_SIZE:  v = (int64_t)va_arg(ap, size_t); break;
            default:        v = va_arg(ap, int); break;
            }
            /* -INT64_MIN taşar; mutlak değeri işaretsiz aritmetikle al. */
            uint64_t mag = v < 0 ? (uint64_t)0 - (uint64_t)v : (uint64_t)v;
            put_number(&w, mag, v < 0, 10, false, &sp);
            break;
        }
        case 'u':
        case 'x':
        case 'X':
        case 'o': {
            uint64_t v;
            switch (len) {
            case LEN_CHAR:  v = (unsigned char)va_arg(ap, unsigned); break;
            case LEN_SHORT: v = (unsigned short)va_arg(ap, unsigned); break;
            case LEN_LONG:  v = va_arg(ap, unsigned long); break;
            case LEN_LLONG: v = va_arg(ap, unsigned long long); break;
            case LEN_SIZE:  v = va_arg(ap, size_t); break;
            default:        v = va_arg(ap, unsigned); break;
            }
            unsigned base = *p == 'u' ? 10 : *p == 'o' ? 8 : 16;
            put_number(&w, v, false, base, *p == 'X', &sp);
            break;
        }
        case 'p': {
            /* Adres: her zaman 0x + 16 basamak, sıfırla doldurulmuş. */
            struct spec ps = { .left = sp.left, .width = sp.width, .precision = 16, .ptr = true };
            put_number(&w, (uint64_t)(uintptr_t)va_arg(ap, void *), false, 16, false, &ps);
            break;
        }
        case 'c': {
            char s[2] = { (char)va_arg(ap, int), '\0' };
            sp.precision = -1;
            put_string(&w, s, &sp);
            break;
        }
        case 's':
            put_string(&w, va_arg(ap, const char *), &sp);
            break;
        case '%':
            put(&w, '%');
            break;
        default:
            /* Bilinmeyen dönüşüm: belirteci olduğu gibi yaz, hatayı görünür kıl. */
            for (const char *q = start; q <= p && *q; q++)
                put(&w, *q);
            if (*p == '\0')
                return w.count;  /* Format "%" ile bitmiş */
            break;
        }
    }
    return w.count;
}

/* ---------- Konsol çıkışı ---------- */

static void out_console(char c, void *ctx)
{
    (void)ctx;
    console_putc(c);
}

int kvprintf(const char *fmt, va_list ap)
{
    return format(out_console, NULL, fmt, ap);
}

int kprintf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = kvprintf(fmt, ap);
    va_end(ap);
    return n;
}

/* ---------- Tampon çıkışı ---------- */

struct buffer {
    char *buf;
    size_t size;
    size_t pos;
};

static void out_buffer(char c, void *ctx)
{
    struct buffer *b = ctx;
    /* Sonlandırıcı '\0' için son baytı boş bırak; fazlası sessizce atılır
     * ama sayılmaya devam eder (dönüş değeri gerekli boyutu söyler). */
    if (b->pos + 1 < b->size)
        b->buf[b->pos] = c;
    b->pos++;
}

int kvsnprintf(char *buf, size_t size, const char *fmt, va_list ap)
{
    struct buffer b = { buf, size, 0 };
    int n = format(out_buffer, &b, fmt, ap);
    if (size > 0)
        buf[b.pos < size ? b.pos : size - 1] = '\0';
    return n;
}

int ksnprintf(char *buf, size_t size, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = kvsnprintf(buf, size, fmt, ap);
    va_end(ap);
    return n;
}
