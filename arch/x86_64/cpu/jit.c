/*
 * jit.c — x86-64 makine kodu üreten küçük fonksiyonlar (jit.h).
 *
 * Kullanılan register'lar: EAX = biriktirici, ECX = sağdaki işlenen,
 * EBX = x, R12D = y, R13D = t (fonksiyon boyunca değişmez).
 * Baytların kaynağı: Intel SDM Cilt 2, komut sayfaları.
 */
#include <stddef.h>
#include "jit.h"
#include "x86_64.h"

static struct jit_code *out;

/* Tek bir komutun baytlarını yazar. */
static void emit(int n, const uint8_t *bytes)
{
    if (out->size + n > (int)sizeof out->bytes || out->count == 512) {
        out->overflow = true;
        return;
    }
    out->starts[out->count++] = out->size;
    for (int i = 0; i < n; i++)
        out->bytes[out->size++] = bytes[i];
}
#define EMIT(...) emit(sizeof((uint8_t[]){ __VA_ARGS__ }), (uint8_t[]){ __VA_ARGS__ })

/* İşlem kodunun ardına 32 bitlik sayı ekler (düşük bayt önce). */
static void emit_with_number(uint8_t opcode, uint32_t v)
{
    EMIT(opcode, (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24));
}

void jit_begin(struct jit_code *code)
{
    out = code;
    out->size = out->count = 0;
    out->overflow = false;
    EMIT(0x53);                     /* push rbx   : bu üçü çağıranın, geri vereceğiz */
    EMIT(0x41, 0x54);               /* push r12 */
    EMIT(0x41, 0x55);               /* push r13 */
    EMIT(0x89, 0xFB);               /* mov ebx, edi    (x) */
    EMIT(0x41, 0x89, 0xF4);         /* mov r12d, esi   (y) */
    EMIT(0x41, 0x89, 0xD5);         /* mov r13d, edx   (t) */
}

void jit_load_variable(char name)
{
    if (name == 'x')
        EMIT(0x89, 0xD8);           /* mov eax, ebx */
    else if (name == 'y')
        EMIT(0x44, 0x89, 0xE0);     /* mov eax, r12d */
    else
        EMIT(0x44, 0x89, 0xE8);     /* mov eax, r13d */
}

void jit_load_number(int32_t value)
{
    emit_with_number(0xB8, (uint32_t)value);    /* mov eax, sayı */
}

void jit_push(void)
{
    EMIT(0x50);                     /* push rax */
}

void jit_binary(char op)
{
    EMIT(0x89, 0xC1);               /* mov ecx, eax : sağdaki */
    EMIT(0x58);                     /* pop rax      : soldaki */
    switch (op) {
    case '+': EMIT(0x01, 0xC8); break;          /* add eax, ecx */
    case '-': EMIT(0x29, 0xC8); break;          /* sub eax, ecx */
    case '*': EMIT(0x0F, 0xAF, 0xC1); break;    /* imul eax, ecx */
    case '&': EMIT(0x21, 0xC8); break;          /* and eax, ecx */
    case '|': EMIT(0x09, 0xC8); break;          /* or eax, ecx */
    case '^': EMIT(0x31, 0xC8); break;          /* xor eax, ecx */
    case '/':
    case '%': {
        /* 64 bitte böl: 32 bitlik en küçük sayı / -1 bile taşmaz. Bölen 0 ise işlemci
         * #DE üretirdi; o durumda bölmenin üstünden atlayıp sonucu 0 yapıyoruz. */
        uint8_t rest = op == '%' ? 5 : 3;       /* Atlanacak: idiv (3) + mov (2) */
        EMIT(0x48, 0x63, 0xC9);                 /* movsxd rcx, ecx */
        EMIT(0x48, 0x98);                       /* cdqe */
        EMIT(0x48, 0x99);                       /* cqo */
        EMIT(0x48, 0x85, 0xC9);                 /* test rcx, rcx */
        EMIT(0x75, 0x04);                       /* jne → bölme */
        EMIT(0x31, 0xC0);                       /* xor eax, eax */
        EMIT(0xEB, rest);                       /* jmp → son */
        EMIT(0x48, 0xF7, 0xF9);                 /* idiv rcx */
        if (op == '%')
            EMIT(0x89, 0xD0);                   /* mov eax, edx : kalan */
        break;
    }
    }
}

void jit_negate(void)
{
    EMIT(0xF7, 0xD8);               /* neg eax */
}

void jit_call(int (*fn)(int))
{
    EMIT(0x89, 0xC7);               /* mov edi, eax */
    emit_with_number(0xB8, (uint32_t)(uintptr_t)fn);    /* mov eax, adres (kernel 4 GiB altında) */
    EMIT(0xFF, 0xD0);               /* call rax */
}

jit_function jit_end(void)
{
    EMIT(0x41, 0x5D);               /* pop r13 */
    EMIT(0x41, 0x5C);               /* pop r12 */
    EMIT(0x5B);                     /* pop rbx */
    EMIT(0xC3);                     /* ret */
    if (out->overflow)
        return NULL;
    page_make_executable((uintptr_t)out->bytes);
    page_make_executable((uintptr_t)out->bytes + sizeof out->bytes - 1);
    jit_sync();
    return (jit_function)(uintptr_t)out->bytes;
}

void jit_sync(void)
{
    /* cpuid "serileştiren" bir komuttur: işlemci önceden okuduğu komutları atıp
     * bellekten yeniden okur, yani yeni yazılan kodu görür. */
    uint32_t a = 0, b, c = 0, d;
    __asm__ volatile ("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d) : : "memory");
}
