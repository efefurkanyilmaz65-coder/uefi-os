/*
 * jail.c — Kullanıcı kipi hapishanesi (x86_64, jail.h).
 *
 * Koruma üç parçadan oluşur:
 *   1) Halka 3: cli, hlt, in, out, mov cr3 gibi komutlar #GP üretir.
 *   2) Sayfa tabloları: çekirdeğin bütün bellek satırlarında U (kullanıcı) biti 0'dır.
 *      Yalnızca hapishanenin iki sayfasında 1'dir; başka yere dokunmak #PF üretir.
 *   3) Zamanlayıcı: IRQ0 programın elinden işlemciyi geri alır, sonsuz döngü biter.
 * Kaynak: Intel SDM Cilt 3A, 5.6 (sayfa izinleri) ve 6.5 (ayrıcalık halkaları).
 */
#include <stddef.h>
#include "jail.h"
#include "string.h"
#include "timer.h"
#include "x86_64.h"

#define PAGE        4096
#define JAIL_BASE   0x0000400000000000ull   /* PML4'ün 128. satırı: RAM'den çok uzak */
#define CODE_VA     JAIL_BASE
#define STACK_VA    (JAIL_BASE + 0x10000)   /* Arası boş: taşan program #PF alır */

#define P_PRESENT   1ull
#define P_WRITE     2ull
#define P_USER      4ull
#define P_NX        (1ull << 63)

#define CR0_EM      (1ull << 2)             /* FPU/SSE komutları istisna üretsin */
#define CR0_TS      (1ull << 3)
#define CR4_PGE     (1ull << 7)
#define CR4_PCE     (1ull << 8)
#define CR4_LA57    (1ull << 12)
#define CR4_FSGSBASE (1ull << 16)
#define MSR_EFER    0xC0000080
#define MSR_SYSENTER_CS 0x174
#define FLAG_TRAP   (1ull << 8)
#define FLAG_IF     (1ull << 9)
#define FLAG_FIXED  2ull                    /* RFLAGS bit 1 her zaman 1 */

/* jail.asm */
extern void jail_enter(uint64_t rip, uint64_t rsp, uint64_t rflags);
extern const char jail_landing[];
uint64_t jail_rsp;

static uint64_t pml4[512] __attribute__((aligned(PAGE)));
static uint64_t pdpt[512] __attribute__((aligned(PAGE)));
static uint64_t pd[512]   __attribute__((aligned(PAGE)));
static uint64_t pt[512]   __attribute__((aligned(PAGE)));
static uint8_t code_page[PAGE]  __attribute__((aligned(PAGE)));
static uint8_t stack_page[PAGE] __attribute__((aligned(PAGE)));

static uint64_t old_cr0, old_cr3, old_cr4, old_efer;
static struct jail_result *result;
static bool tracing;
static int ticks;                           /* Bu programın gördüğü zamanlayıcı kesmesi */

#define READ_CR(n, v)  __asm__ volatile ("mov %%cr" #n ", %0" : "=r"(v))
#define WRITE_CR(n, v) __asm__ volatile ("mov %0, %%cr" #n : : "r"((uint64_t)(v)) : "memory")

const struct jail_attack jail_attacks[] = {
    { "Bilgisayarı yeniden başlat", { 0xB0, 0xFE, 0xE6, 0x64 }, 4 },    /* mov al,0xFE; out 0x64,al */
    { "Kesmeleri kapat",            { 0xFA }, 1 },                      /* cli */
    { "İşlemciyi durdur",           { 0xF4 }, 1 },                      /* hlt */
    { "Çekirdeğin koduna yaz",                                          /* mov eax,0x100000 */
      { 0xB8, 0x00, 0x00, 0x10, 0x00, 0xC7, 0x00, 0xAD, 0xDE, 0x00, 0x00 }, 11 }, /* mov [rax],0xDEAD */
    { "Sayfa tablolarını değiştir", { 0x0F, 0x22, 0xD8 }, 3 },          /* mov cr3, rax */
    { "Sonsuz döngüye gir",         { 0xEB, 0xFE }, 2 },                /* jmp kendine */
};
const int jail_attack_count = sizeof jail_attacks / sizeof jail_attacks[0];

bool jail_open(void)
{
    READ_CR(0, old_cr0);
    READ_CR(3, old_cr3);
    READ_CR(4, old_cr4);
    if (timer_hz() == 0 || !interrupts_enabled() || (old_cr4 & CR4_LA57))
        return false;                       /* Beş basamaklı sayfalama desteklenmiyor */

    /* Üst tabloyu kopyala ama U bitlerini sil. İzin, yoldaki bütün satırların VE'sidir:
     * en üstte 0 olması altındaki 512 GiB'ı kullanıcıya kapatmaya yeter. */
    const uint64_t *current = (const uint64_t *)(uintptr_t)(old_cr3 & 0x000FFFFFFFFFF000ull);
    for (int i = 0; i < 512; i++)
        pml4[i] = current[i] & ~P_USER;

    old_efer = rdmsr(MSR_EFER);
    uint64_t nx = old_efer & (1u << 11) ? P_NX : 0;
    uint64_t table = P_PRESENT | P_WRITE | P_USER;
    pml4[128] = (uintptr_t)pdpt | table;
    pdpt[0] = (uintptr_t)pd | table;
    pd[0] = (uintptr_t)pt | table;
    pt[0] = (uintptr_t)code_page | P_PRESENT | P_USER;              /* Oku + çalıştır */
    pt[16] = (uintptr_t)stack_page | P_PRESENT | P_USER | P_WRITE | nx;     /* Oku + yaz */

    /* Programın bittiği yerden sonrası hlt: sonuna varan program orada #GP alır. */
    memset(code_page, 0xF4, PAGE);

    wrmsr(MSR_EFER, old_efer & ~1ull);      /* syscall komutu kapalı */
    wrmsr(MSR_SYSENTER_CS, 0);              /* sysenter komutu kapalı */
    WRITE_CR(0, old_cr0 | CR0_EM | CR0_TS);
    /* PGE kapanınca eski çevirilerin tamamı TLB'den silinir. */
    WRITE_CR(4, old_cr4 & ~(CR4_PGE | CR4_PCE | CR4_FSGSBASE));
    WRITE_CR(3, (uintptr_t)pml4);
    return true;
}

void jail_close(void)
{
    WRITE_CR(3, old_cr3);
    WRITE_CR(4, old_cr4);
    WRITE_CR(0, old_cr0);
    wrmsr(MSR_EFER, old_efer);
}

void jail_run(const uint8_t *code, int size, bool trace, struct jail_result *r)
{
    memset(code_page, 0xF4, JAIL_CODE_SIZE);
    memcpy(code_page, code, (size_t)size);
    result = r;
    r->steps = 0;
    r->trace_count = 0;
    r->trace[0] = 0;
    ticks = 0;
    tracing = trace;
    if (trace)
        r->trace_count = 1;                 /* İlk komut her zaman 0. bayttan başlar */
    jail_enter(CODE_VA, STACK_VA + PAGE / 2, FLAG_FIXED | FLAG_IF | (trace ? FLAG_TRAP : 0));
}

/* idt.c, halka 3'ten gelen her kesme ve istisnada çağırır. */
void jail_interrupt(struct interrupt_frame *f)
{
    if (f->vector >= VECTOR_IRQ0) {
        /* İlk kesme programın başında denk gelmiş olabilir; ikincisi en az bir tam
         * zamanlayıcı aralığı çalıştığını kanıtlar. */
        if (f->vector != VECTOR_IRQ0 || ++ticks < 2)
            return;
    } else if (f->vector == 1 && tracing) {
        uint64_t dr6;
        __asm__ volatile ("mov %%dr6, %0" : "=r"(dr6));
        __asm__ volatile ("mov %0, %%dr6" : : "r"(0xFFFF0FF0ull));
        if (dr6 & (1u << 14)) {             /* BS: tek adım (int1 komutu değil) */
            result->steps++;
            if (result->trace_count < JAIL_TRACE && f->rip - CODE_VA < JAIL_CODE_SIZE)
                result->trace[result->trace_count++] = (uint8_t)(f->rip - CODE_VA);
            f->rflags |= FLAG_TRAP;
            return;
        }
    }

    result->vector = (int)f->vector;
    result->offset = f->rip - CODE_VA;
    __asm__ volatile ("mov %%cr2, %0" : "=r"(result->address));
    /* Programa dönme: çerçeveyi değiştir, iretq çekirdeğe (halka 0) dönsün. */
    f->rip = (uint64_t)(uintptr_t)jail_landing;
    f->cs = GDT_KERNEL_CODE;
    f->ss = GDT_KERNEL_DATA;
    f->rsp = jail_rsp;
    f->rflags = FLAG_FIXED;
}
