/*
 * x86_64.h — x86_64 katmanının İÇ başlığı.
 *
 * Yalnızca arch/x86_64/ altındaki dosyalar kullanır; ortak kernel kodu
 * bunu include etmez (ortak arayüz kernel/include/arch.h'tedir).
 */
#ifndef ARCH_X86_64_H
#define ARCH_X86_64_H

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

/* isr.asm'deki ortak giriş noktasının çağırdığı C fonksiyonu (cpu/exception.c). */
void exception_dispatch(struct interrupt_frame *f);

/* Hata anındaki RIP, RSP ve RBP'den çağrı yığınını yazar (cpu/unwind.c). */
void unwind_print(uint64_t rip, uint64_t rsp, uint64_t rbp);

#endif /* ARCH_X86_64_H */
