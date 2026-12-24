/*
 * exception.c — İşlemci istisnalarının C tarafı ve hata ekranı (x86_64).
 *
 * isr.asm her istisnada register'ları yığına kaydedip exception_dispatch'i çağırır.
 * Burada iki durum var:
 *   - #BP (int3): kurtarılabilir. Sayacı artırıp geri döneriz, program kaldığı
 *     yerden devam eder. Açılış testi bunu kullanır.
 *   - Diğer her şey: çekirdekte bir hata var demektir. Ne olduğunu, nerede olduğunu
 *     ve oraya hangi çağrılarla gelindiğini ekrana ve seri porta yazıp dururuz.
 */
#include <stdbool.h>
#include <stdint.h>
#include "arch.h"
#include "x86_64.h"
#include "kprintf.h"
#include "fbcon.h"
#include "ksym.h"

#define VECTOR_DEBUG      1
#define VECTOR_BREAKPOINT 3
#define VECTOR_PAGE_FAULT 14

static const struct {
    const char *mnemonic;
    const char *name;
} exceptions[32] = {
    [0]  = { "#DE", "Sıfıra bölme" },
    [1]  = { "#DB", "Hata ayıklama" },
    [2]  = { "NMI", "Maskelenemeyen kesme" },
    [3]  = { "#BP", "Kesme noktası (int3)" },
    [4]  = { "#OF", "Taşma" },
    [5]  = { "#BR", "Sınır aşımı" },
    [6]  = { "#UD", "Geçersiz komut" },
    [7]  = { "#NM", "FPU kullanılamıyor" },
    [8]  = { "#DF", "Çift hata" },
    [9]  = { "---", "Eski koprosesör hatası" },
    [10] = { "#TS", "Geçersiz TSS" },
    [11] = { "#NP", "Segment yok" },
    [12] = { "#SS", "Yığın segmenti hatası" },
    [13] = { "#GP", "Genel koruma hatası" },
    [14] = { "#PF", "Sayfa hatası" },
    [15] = { "---", "Ayrılmış" },
    [16] = { "#MF", "x87 kayan nokta hatası" },
    [17] = { "#AC", "Hizalama denetimi" },
    [18] = { "#MC", "Makine denetimi" },
    [19] = { "#XM", "SIMD kayan nokta hatası" },
    [20] = { "#VE", "Sanallaştırma istisnası" },
    [21] = { "#CP", "Denetim akışı koruması" },
    [29] = { "#VC", "VMM iletişim istisnası" },
    [30] = { "#SX", "Güvenlik istisnası" },
};

static volatile uint32_t breakpoint_count;
static volatile bool breakpoint_quiet;

static uint64_t read_cr0(void) { uint64_t v; __asm__ volatile ("mov %%cr0, %0" : "=r"(v)); return v; }
static uint64_t read_cr2(void) { uint64_t v; __asm__ volatile ("mov %%cr2, %0" : "=r"(v)); return v; }
static uint64_t read_cr3(void) { uint64_t v; __asm__ volatile ("mov %%cr3, %0" : "=r"(v)); return v; }
static uint64_t read_cr4(void) { uint64_t v; __asm__ volatile ("mov %%cr4, %0" : "=r"(v)); return v; }

/* Sayfa hatası kodunun bitleri (Intel SDM 3A, 4.7) */
static void print_page_fault_code(uint64_t code)
{
    kprintf("  (%s, %s, %s%s%s)",
            code & 0x01 ? "izin ihlali" : "sayfa yok",
            code & 0x02 ? "yazma" : "okuma",
            code & 0x04 ? "kullanıcı" : "çekirdek",
            code & 0x08 ? ", ayrılmış bit" : "",
            code & 0x10 ? ", komut getirme" : "");
}

static void reg(const char *name, uint64_t v)
{
    kprintf("  %-3s %016llx", name, (unsigned long long)v);
}

static _Noreturn void exception_screen(const struct interrupt_frame *f)
{
    uint64_t v = f->vector;
    const char *mn = v < 32 && exceptions[v].mnemonic ? exceptions[v].mnemonic : "?";
    const char *nm = v < 32 && exceptions[v].name ? exceptions[v].name : "Bilinmeyen";

    kprintf("\n" ANSI_BOLD "\033[97m\033[41m"
            " ══════════════════  İŞLEMCİ İSTİSNASI  ══════════════════ "
            ANSI_RESET "\n");
    kprintf(ANSI_BOLD ANSI_RED "  %s  %s" ANSI_RESET "   (vektör %llu)\n",
            mn, nm, (unsigned long long)v);

    kprintf("  Hata kodu : 0x%llx", (unsigned long long)f->error_code);
    if (v == VECTOR_PAGE_FAULT)
        print_page_fault_code(f->error_code);
    kprintf("\n");
    if (v == VECTOR_PAGE_FAULT)
        kprintf("  CR2       : 0x%016llx  (erişilmek istenen adres)\n",
                (unsigned long long)read_cr2());

    kprintf("  RIP       : 0x%016llx  " ANSI_BOLD ANSI_YELLOW, (unsigned long long)f->rip);
    ksym_print(f->rip);
    kprintf(ANSI_RESET "\n\n");

    reg("RAX", f->rax); reg("RBX", f->rbx); reg("RCX", f->rcx); kprintf("\n");
    reg("RDX", f->rdx); reg("RSI", f->rsi); reg("RDI", f->rdi); kprintf("\n");
    reg("RBP", f->rbp); reg("RSP", f->rsp); reg("R8",  f->r8);  kprintf("\n");
    reg("R9",  f->r9);  reg("R10", f->r10); reg("R11", f->r11); kprintf("\n");
    reg("R12", f->r12); reg("R13", f->r13); reg("R14", f->r14); kprintf("\n");
    reg("R15", f->r15); reg("FLG", f->rflags);
    kprintf("  CS %02llx  SS %02llx\n", (unsigned long long)f->cs, (unsigned long long)f->ss);
    reg("CR0", read_cr0()); reg("CR3", read_cr3()); reg("CR4", read_cr4()); kprintf("\n");

    kprintf("\n" ANSI_BOLD "Çağrı yığını" ANSI_RESET " (en son çağrılan en üstte):\n");
    kprintf("  #0  0x%016llx  ", (unsigned long long)f->rip);
    ksym_print(f->rip);
    kprintf("   <- hata burada\n");
    unwind_print(f->rip, f->rsp, f->rbp);

    kprintf("\nSistem durduruldu.\n");
    arch_halt();
}

void exception_dispatch(struct interrupt_frame *f)
{
    if (f->vector == VECTOR_BREAKPOINT) {
        breakpoint_count++;
        if (!breakpoint_quiet) {
            kprintf("int3 yakalandı (RIP 0x%llx, ", (unsigned long long)f->rip);
            ksym_print(f->rip);
            kprintf("), kaldığı yerden devam ediliyor.\n");
        }
        return;     /* isr.asm iretq ile int3'ün arkasındaki komuta döner */
    }

    if (f->vector == VECTOR_DEBUG && step_handle(f))
        return;     /* Tek adım kipi: iretq sıradaki komutu çalıştırır (step.c) */
    if (recover_catch(f))
        return;     /* Kurtarma noktası var: iretq oraya döner (recover.c) */

    /* Hata ekranı yazılırken yeni bir istisna olursa (ör. ekran kodu bozuksa)
     * aynı yoldan tekrar geçmeyelim: yalnızca seri porta kısa bir satır yazıp duralım. */
    static bool in_exception;
    if (in_exception) {
        const char *s = "\r\n*** istisna sirasinda yeni istisna, durduruldu ***\r\n";
        while (*s)
            arch_serial_putc(*s++);
        arch_halt();
    }
    in_exception = true;
    exception_screen(f);
}

void arch_breakpoint(void)
{
    breakpoint_quiet = true;
    __asm__ volatile ("int3");
    breakpoint_quiet = false;
}

uint32_t arch_breakpoint_count(void)
{
    return breakpoint_count;
}

/* Gösterim için bilerek istisna üretir. Derleyici "bu kod hiçbir şey yapmıyor"
 * deyip silmesin diye volatile kullanıyoruz. */
void arch_crash_test(const char *kind)
{
    if (kind[0] == 'd' && kind[1] == 'e') {             /* #DE: sıfıra bölme */
        volatile int zero = 0;
        volatile int x = 42 / zero;
        (void)x;
    } else if (kind[0] == 'u' && kind[1] == 'd') {      /* #UD: ud2 = "geçersiz komut" */
        __asm__ volatile ("ud2");
    } else if (kind[0] == 'g' && kind[1] == 'p') {      /* #GP: kanonik olmayan adres */
        *(volatile uint64_t *)0x8000000000000000ull = 1;
    } else if (kind[0] == 'p' && kind[1] == 'f') {      /* #PF: eşlenmemiş (ama kanonik) adres */
        *(volatile uint64_t *)0x00007fff00000000ull = 1;
    } else if (kind[0] == 'b' && kind[1] == 'p') {      /* #BP: yakalanır ve devam edilir */
        __asm__ volatile ("int3");
    }
}
