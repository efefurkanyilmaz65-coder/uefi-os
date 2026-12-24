/*
 * step.c — Bir fonksiyonu komut komut çalıştırma (x86_64, step.h).
 *
 * #DB geldiğinde yığındaki kesme çerçevesi, durdurulan kodun bütün register'larını
 * içerir. on_step'e onları gösteririz; iretq ile dönünce işlemci sıradaki komutu
 * çalıştırır ve yeniden durur. İşlemci istisnaya girerken TF'yi kendisi kapattığı
 * için on_step'in kendi komutları izlenmez.
 */
#include "step.h"
#include "x86_64.h"

/* step.asm */
extern void step_call(void (*fn)(void *), void *arg);
extern const char step_call_end[];

const char *const step_reg_names[STEP_REGS] = {
    "RAX", "RBX", "RCX", "RDX", "RSI", "RDI", "RBP", "RSP",
    "R8 ", "R9 ", "R10", "R11", "R12", "R13", "R14", "R15",
};

static bool (*callback)(const struct step_state *);
static uint64_t target;             /* İzlenen fonksiyonun adresi */
static bool inside;                 /* target'a girildi mi */

bool step_handle(struct interrupt_frame *f)
{
    if (!callback)
        return false;               /* Bu #DB bizim değil */

    /* step_call'un kendi birkaç komutu da tek adımla geçer; onları göstermeyiz. */
    bool wrapper = f->rip >= (uint64_t)(uintptr_t)step_call &&
                   f->rip < (uint64_t)(uintptr_t)step_call_end;
    if (f->rip == target)
        inside = true;
    if (!inside)
        return true;
    if (wrapper)
        inside = false;             /* fn döndü: bu son çağrı */

    struct step_state s = {
        .pc = f->rip, .flags = f->rflags,
        .regs = { f->rax, f->rbx, f->rcx, f->rdx, f->rsi, f->rdi, f->rbp, f->rsp,
                  f->r8, f->r9, f->r10, f->r11, f->r12, f->r13, f->r14, f->r15 },
    };
    /* İstisnaya girince kesmeler de kapandı. on_step tuş ve zaman beklediği için aç. */
    bool interrupts_were_on = f->rflags & (1u << 9);
    if (interrupts_were_on)
        __asm__ volatile ("sti");
    bool go_on = callback(&s);
    __asm__ volatile ("cli");

    if (!go_on) {
        f->rflags &= ~0x100ull;     /* TF = 0: kalanı normal hızda */
        callback = 0;
    }
    return true;
}

void step_run(void (*fn)(void *), void *arg, bool (*on_step)(const struct step_state *))
{
    target = (uint64_t)(uintptr_t)fn;
    inside = false;
    callback = on_step;
    step_call(fn, arg);
    callback = 0;
}

/* ---------------- Komut adları ----------------
 *
 * Tam bir disassembler değil: yalnızca işlem kodunu (opcode) tanır, işlenenleri
 * çözmez. Kaynak: Intel SDM Cilt 2, Ek A "Opcode Map". */

struct opcode { uint8_t first, last; const char *name, *meaning; };

static const struct opcode one_byte[] = {
    { 0x50, 0x57, "push", "yığına koy" },       { 0x58, 0x5F, "pop", "yığından al" },
    { 0x63, 0x63, "movsxd", "işaretli taşı" },  { 0x69, 0x69, "imul", "çarp" },
    { 0x68, 0x68, "push", "yığına koy" },       { 0x6A, 0x6A, "push", "yığına koy" },
    { 0x6B, 0x6B, "imul", "çarp" },             { 0x84, 0x85, "test", "bitlerine bak" },
    { 0x86, 0x87, "xchg", "yer değiştir" },     { 0x88, 0x8B, "mov", "taşı" },
    { 0x8D, 0x8D, "lea", "adresi hesapla" },    { 0x90, 0x90, "nop", "hiçbir şey yapma" },
    { 0x98, 0x98, "cdqe", "genişlet" },         { 0x99, 0x99, "cdq", "genişlet" },
    { 0xA8, 0xA9, "test", "bitlerine bak" },    { 0xB0, 0xBF, "mov", "sayıyı yükle" },
    { 0xC6, 0xC7, "mov", "sayıyı yaz" },        { 0xC9, 0xC9, "leave", "çerçeveyi kapat" },
};
static const struct opcode two_byte[] = {       /* 0F ile başlayanlar */
    { 0x1F, 0x1F, "nop", "hiçbir şey yapma" },  { 0x40, 0x4F, "cmov", "koşullu taşı" },
    { 0x90, 0x9F, "set", "koşulu yaz" },        { 0xA3, 0xA3, "bt", "bite bak" },
    { 0xAF, 0xAF, "imul", "çarp" },             { 0xB6, 0xB7, "movzx", "genişletip taşı" },
    { 0xBA, 0xBA, "bt", "bite bak" },           { 0xBE, 0xBF, "movsx", "işaretli taşı" },
};
static const char *const arithmetic[8][2] = {
    { "add", "topla" }, { "or", "VEYA" }, { "adc", "eldeyle topla" }, { "sbb", "ödünçle çıkar" },
    { "and", "VE" }, { "sub", "çıkar" }, { "xor", "XOR" }, { "cmp", "karşılaştır" },
};
static const char *const shifts[8][2] = {
    { "rol", "sola döndür" }, { "ror", "sağa döndür" }, { "rcl", "sola döndür" },
    { "rcr", "sağa döndür" }, { "shl", "sola kaydır" }, { "shr", "sağa kaydır" },
    { "shl", "sola kaydır" }, { "sar", "sağa kaydır" },
};
static const char *const unary[8][2] = {
    { "test", "bitlerine bak" }, { "test", "bitlerine bak" }, { "not", "bitleri çevir" },
    { "neg", "işareti çevir" }, { "mul", "çarp" }, { "imul", "çarp" }, { "div", "böl" },
    { "idiv", "böl" },
};
static const char *const jumps[16][2] = {
    { "jo", "taştıysa atla" }, { "jno", "taşmadıysa atla" }, { "jb", "küçükse atla" },
    { "jae", "küçük değilse atla" }, { "je", "eşitse atla" }, { "jne", "eşit değilse atla" },
    { "jbe", "büyük değilse atla" }, { "ja", "büyükse atla" }, { "js", "eksiyse atla" },
    { "jns", "eksi değilse atla" }, { "jp", "çiftse atla" }, { "jnp", "tekse atla" },
    { "jl", "küçükse atla" }, { "jge", "küçük değilse atla" }, { "jle", "büyük değilse atla" },
    { "jg", "büyükse atla" },
};

int step_describe(uint64_t pc, const char **name, const char **meaning)
{
    const uint8_t *p = (const uint8_t *)(uintptr_t)pc, *start = p;
    *name = "?";
    *meaning = "";
    while (*p == 0x66 || *p == 0xF2 || *p == 0xF3 || *p == 0x2E)
        p++;                                        /* Boyut ve tekrar önekleri */
    if ((*p & 0xF0) == 0x40)
        p++;                                        /* REX: 64 bit / r8-r15 */
    uint8_t op = *p, group = (p[1] >> 3) & 7;       /* Bazı kodlarda işi ikinci bayt seçer */
    const char *const *pair = 0;
    int branch = 0;

    if (op < 0x40 && (op & 7) < 6)         pair = arithmetic[op >> 3];
    else if (op >= 0x80 && op <= 0x83)     pair = arithmetic[group];
    else if (op == 0xC0 || op == 0xC1 || (op >= 0xD0 && op <= 0xD3)) pair = shifts[group];
    else if (op == 0xF6 || op == 0xF7)     pair = unary[group];
    else if (op >= 0x70 && op <= 0x7F)     { pair = jumps[op & 15]; branch = 2; }
    else if (op == 0x0F && p[1] >= 0x80 && p[1] <= 0x8F) { pair = jumps[p[1] & 15]; branch = 6; }
    else if (op == 0xEB || op == 0xE9)     { *name = "jmp";  *meaning = "atla";      branch = op == 0xEB ? 2 : 5; }
    else if (op == 0xE8)                   { *name = "call"; *meaning = "fonksiyonu çağır"; branch = 5; }
    else if (op == 0xC3)                   { *name = "ret";  *meaning = "çağırana dön";     branch = 1; }
    else if (op == 0xFF && p[1] >= 0xD0 && p[1] <= 0xD7) {     /* Adres register'da */
        *name = "call";
        *meaning = "fonksiyonu çağır";
        branch = 2;
    } else if (op == 0xFE || op == 0xFF) {
        *name = group == 0 ? "inc" : group == 1 ? "dec" : "?";
        *meaning = group == 0 ? "bir artır" : group == 1 ? "bir azalt" : "";
    } else {
        const struct opcode *table = one_byte;
        unsigned count = sizeof one_byte / sizeof one_byte[0];
        if (op == 0x0F) {
            table = two_byte;
            count = sizeof two_byte / sizeof two_byte[0];
            op = p[1];
        }
        for (unsigned i = 0; i < count; i++)
            if (op >= table[i].first && op <= table[i].last) {
                *name = table[i].name;
                *meaning = table[i].meaning;
            }
    }
    if (pair) {
        *name = pair[0];
        *meaning = pair[1];
    }
    return branch ? (int)(p - start) + branch : 0;
}
