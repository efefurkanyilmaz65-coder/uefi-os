/*
 * x86_64.h — x86_64 katmanının İÇ başlığı.
 *
 * Yalnızca arch/x86_64/ altındaki dosyalar kullanır; ortak kernel kodu
 * bunu include etmez (ortak arayüz kernel/include/arch.h'tedir).
 */
#ifndef ARCH_X86_64_H
#define ARCH_X86_64_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Port I/O: x86'da bazı cihazların register'larına bellek adresiyle değil,
 * ayrı bir 64K'lık "I/O port" adres alanı üzerinden in/out komutlarıyla
 * erişilir. ARM'da böyle bir alan yoktur (her şey MMIO).
 */

/* outb: AL'deki baytı DX'teki porta yaz. "Nd": port 0-255 ise sabit, değilse DX. */
static inline void outb(uint16_t port, uint8_t val)
{
    __asm__ volatile ("outb %0, %1" : : "a"(val), "Nd"(port));
}

/* inb: porttan bir bayt oku. */
static inline uint8_t inb(uint16_t port)
{
    uint8_t val;
    __asm__ volatile ("inb %1, %0" : "=a"(val) : "Nd"(port));
    return val;
}

/* 16 ve 32 bitlik port erişimi (PCI yapılandırması ve ses kartı). */
static inline void outw(uint16_t port, uint16_t val)
{
    __asm__ volatile ("outw %0, %1" : : "a"(val), "Nd"(port));
}

static inline uint16_t inw(uint16_t port)
{
    uint16_t val;
    __asm__ volatile ("inw %1, %0" : "=a"(val) : "Nd"(port));
    return val;
}

static inline void outl(uint16_t port, uint32_t val)
{
    __asm__ volatile ("outl %0, %1" : : "a"(val), "Nd"(port));
}

static inline uint32_t inl(uint16_t port)
{
    uint32_t val;
    __asm__ volatile ("inl %1, %0" : "=a"(val) : "Nd"(port));
    return val;
}

/* MSR: işlemcinin model özel ayar register'ları. 64 bitlik değer EDX:EAX'e bölünür. */
static inline uint64_t rdmsr(uint32_t msr)
{
    uint32_t lo, hi;
    __asm__ volatile ("rdmsr" : "=a"(lo), "=d"(hi) : "c"(msr));
    return ((uint64_t)hi << 32) | lo;
}

static inline void wrmsr(uint32_t msr, uint64_t value)
{
    __asm__ volatile ("wrmsr" : : "c"(msr), "a"((uint32_t)value), "d"((uint32_t)(value >> 32)));
}

/* drivers/serial.c */
void serial_init(void);

/* ---------------- Kesmeler (cpu/gdt.c, cpu/idt.c, cpu/isr.asm, cpu/exception.c) ---------------- */

/* GDT'deki seçiciler (seçici = girdi numarası x 8). cpu/gdt.c ile aynı sırada olmalı. */
#define GDT_KERNEL_CODE 0x08
#define GDT_KERNEL_DATA 0x10
#define GDT_TSS         0x18

/*
 * Bir istisna geldiğinde yığında oluşan yapı. Aşağıdan yukarıya:
 *   isr.asm'in ittiği 15 genel register  (en son itilen r15 en düşük adreste)
 *   isr.asm'in ittiği vektör numarası
 *   hata kodu (işlemci itmiyorsa isr.asm sahte 0 iter)
 *   işlemcinin kendisinin ittiği RIP, CS, RFLAGS, RSP, SS
 * Alanların SIRASI isr.asm'deki push sırasının TERSİ olmalı.
 */
struct interrupt_frame {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rbp, rdi, rsi, rdx, rcx, rbx, rax;
    uint64_t vector;
    uint64_t error_code;
    uint64_t rip, cs, rflags, rsp, ss;   /* İşlemcinin ittikleri */
};

void gdt_init(void);
void idt_init(void);
void jail_interrupt(struct interrupt_frame *f);  /* Halka 3 kesildi (cpu/jail.c) */
void idt_load(void);        /* Tabloyu çalışan çekirdeğe tanıtır (lidt) */

/* Adresin bulunduğu sayfanın "çalıştırılamaz" (NX) işaretini kaldırır (cpu/paging.c). */
void page_make_executable(uint64_t address);

/* Vektör numaraları: 0-31 istisnalar, 32-47 PIC'ten gelen IRQ 0-15. */
#define VECTOR_IRQ0          32
#define VECTOR_APIC_SPURIOUS 0xFF

/* isr.asm'deki ortak giriş noktasının çağırdığı C fonksiyonu (cpu/idt.c):
 * vektöre göre exception_dispatch'i ya da irq_dispatch'i çağırır. */
void interrupt_dispatch(struct interrupt_frame *f);

/* İşlemci istisnaları (cpu/exception.c). */
void exception_dispatch(struct interrupt_frame *f);

/* Kurtarma noktası varsa çerçeveyi oraya döndürür ve true döner (cpu/recover.c). */
bool recover_catch(struct interrupt_frame *f);

/* Tek adım kipi açıksa #DB'yi işler ve true döner (cpu/step.c). */
bool step_handle(struct interrupt_frame *f);

/* Hata anındaki RIP, RSP ve RBP'den çağrı yığınını yazar (cpu/unwind.c). */
void unwind_print(uint64_t rip, uint64_t rsp, uint64_t rbp);

/* ---------------- Donanım kesmeleri (drivers/pic.c) ---------------- */

void pic_init(void);

/* irq (0-15) gelince çağrılacak fonksiyon. Kesmeler kapalıyken çalışır; kısa olmalı. */
void irq_register(int irq, void (*handler)(void));
void irq_unmask(int irq);       /* Hattı aç */
void irq_mask(int irq);         /* Hattı kapat */
void irq_dispatch(int irq);

/* Yerel APIC: bu çekirdeğin numarası ve başka çekirdeğe kesme (IPI) gönderme. */
uint32_t apic_id(void);
void apic_send_ipi(uint32_t target, uint32_t command);

/* PIT'i 100 Hz'e kurar ve kesmeleri açar (drivers/pit.c). Tik gelmiyorsa
 * kesmeleri yeniden kapatıp false döner. */
bool pit_start(void);

/* RFLAGS'ın 9. biti (IF): 1 ise kesmeler açık. */
static inline bool interrupts_enabled(void)
{
    uint64_t rflags;
    __asm__ volatile ("pushfq; pop %0" : "=r"(rflags));
    return rflags & (1ull << 9);
}

#endif /* ARCH_X86_64_H */
