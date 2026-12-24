/*
 * pic.c — 8259 kesme denetleyicisi (PIC) ve IRQ dağıtıcı.
 *
 * Aygıtlar "bana bak" demek için bir kesme hattını (IRQ) kaldırır. PC'de bu
 * hatları iki 8259 yongası toplar: ana yonga IRQ 0-7'yi, ona 2. hattan bağlı
 * yardımcı yonga IRQ 8-15'i. PIC de işlemciye bir vektör numarası verir.
 *
 * Neden yeniden ayarlıyoruz? PIC'in eski varsayılanı IRQ0'ı vektör 8'e koyar;
 * orada işlemcinin çift hata istisnası (#DF) var. İkisi karışmasın diye
 * IRQ 0-15'i, istisnaların (0-31) hemen arkasına, 32-47'ye taşıyoruz.
 *
 * Kaynak: Intel 8259A veri sayfası, OSDev Wiki "8259 PIC",
 * Intel SDM Cilt 3A, 11. bölüm (yerel APIC, "virtual wire").
 */
#include <stdbool.h>
#include <stdint.h>
#include "arch.h"
#include "x86_64.h"

#define PIC1_COMMAND 0x20
#define PIC1_DATA    0x21       /* Okunup yazılınca maske: bit 1 = hat kapalı */
#define PIC2_COMMAND 0xA0
#define PIC2_DATA    0xA1

#define ICW1_INIT    0x11       /* Kuruluma başla, ICW4 de gelecek */
#define ICW4_8086    0x01
#define PIC_EOI      0x20       /* "Bu kesmeyi bitirdim" */
#define PIC_READ_ISR 0x0B       /* Komut portu artık hizmetteki kesmeleri göstersin */

#define IRQ_COUNT    16
#define IRQ_CASCADE  2          /* Yardımcı PIC'in ana PIC'e bağlı olduğu hat */

static void (*handlers[IRQ_COUNT])(void);
static volatile uint32_t spurious_count;
static volatile uint32_t irq_counts[IRQ_COUNT];

/* Eski yongalar art arda yazmaya yetişemeyebilir. 0x80'e yazmak zararsızdır
 * ve yaklaşık 1 mikrosaniye sürer. */
static void pic_write(uint16_t port, uint8_t value)
{
    outb(port, value);
    outb(0x80, 0);
}

/* ---------------- Yerel APIC: PIC'in önünü açmak ----------------
 *
 * Bugünkü işlemcilerde PIC'in çıkışı doğrudan işlemciye değil, işlemcinin içindeki
 * yerel APIC'in LINT0 ucuna gelir. Bellenim APIC'i nasıl bıraktıysa öyle kalmıştır:
 * kendi zamanlayıcısı hâlâ kesme üretiyor, LINT0 kapalı olabilir. "Virtual wire"
 * ayarı APIC'e "LINT0'dan geleni PIC kesmesi say, olduğu gibi geçir" der. */
#define MSR_APIC_BASE     0x1B
#define APIC_BASE_X2APIC  (1u << 10)
#define APIC_BASE_ENABLE  (1u << 11)
#define APIC_SPURIOUS     0xF0
#define APIC_LVT_TIMER    0x320
#define APIC_LVT_LINT0    0x350
#define APIC_LVT_LINT1    0x360
#define APIC_ID           0x20
#define APIC_ICR_LOW      0x300     /* Yazılınca kesme gönderilir */
#define APIC_ICR_HIGH     0x310     /* Hedef çekirdek */
#define ICR_BUSY          (1u << 12)
#define LVT_MASKED        0x10000
#define LVT_EXTINT        0x700
#define LVT_NMI           0x400

static void apic_write(uint64_t base, uint32_t reg, uint32_t value)
{
    if (base & APIC_BASE_X2APIC)            /* Yeni biçim: register'lar MSR olarak */
        wrmsr(0x800 + (reg >> 4), value);
    else                                    /* Eski biçim: bellek adresi olarak */
        *(volatile uint32_t *)(uintptr_t)((base & 0xFFFFFF000ull) + reg) = value;
}

static uint32_t apic_read(uint64_t base, uint32_t reg)
{
    return *(volatile uint32_t *)(uintptr_t)((base & 0xFFFFFF000ull) + reg);
}

uint32_t apic_id(void)
{
    uint64_t base = rdmsr(MSR_APIC_BASE);
    if (base & APIC_BASE_X2APIC)
        return (uint32_t)rdmsr(0x800 + (APIC_ID >> 4));
    return apic_read(base, APIC_ID) >> 24;
}

void apic_send_ipi(uint32_t target, uint32_t command)
{
    uint64_t base = rdmsr(MSR_APIC_BASE);
    if (base & APIC_BASE_X2APIC) {          /* Hedef ve komut tek 64 bitlik yazmada */
        wrmsr(0x800 + (APIC_ICR_LOW >> 4), (uint64_t)target << 32 | command);
        return;
    }
    apic_write(base, APIC_ICR_HIGH, target << 24);
    apic_write(base, APIC_ICR_LOW, command);
    while (apic_read(base, APIC_ICR_LOW) & ICR_BUSY)
        __asm__ volatile ("pause");
}

static void apic_virtual_wire(void)
{
    uint64_t base = rdmsr(MSR_APIC_BASE);
    if (!(base & APIC_BASE_ENABLE))
        return;                             /* APIC kapalı: PIC zaten doğrudan bağlı */
    apic_write(base, APIC_SPURIOUS, 0x100 | VECTOR_APIC_SPURIOUS);  /* bit 8: APIC açık */
    apic_write(base, APIC_LVT_TIMER, LVT_MASKED);   /* Bellenimin zamanlayıcısını sustur */
    apic_write(base, APIC_LVT_LINT0, LVT_EXTINT);
    apic_write(base, APIC_LVT_LINT1, LVT_NMI);
}

/* ---------------- PIC ---------------- */

void pic_init(void)
{
    /* Kurulum dört bayttır (ICW1-ICW4) ve bu sırayla gönderilmelidir. */
    pic_write(PIC1_COMMAND, ICW1_INIT);
    pic_write(PIC2_COMMAND, ICW1_INIT);
    pic_write(PIC1_DATA, VECTOR_IRQ0);              /* ICW2: IRQ 0-7  → 32-39 */
    pic_write(PIC2_DATA, VECTOR_IRQ0 + 8);          /*       IRQ 8-15 → 40-47 */
    pic_write(PIC1_DATA, 1 << IRQ_CASCADE);         /* ICW3: yardımcı hangi hatta (bit) */
    pic_write(PIC2_DATA, IRQ_CASCADE);              /*       yardımcının numarası */
    pic_write(PIC1_DATA, ICW4_8086);
    pic_write(PIC2_DATA, ICW4_8086);

    /* Hepsi maskeli: bir hat ancak sürücüsü hazır olunca irq_unmask ile açılır. */
    pic_write(PIC1_DATA, 0xFF);
    pic_write(PIC2_DATA, 0xFF);

    apic_virtual_wire();
}

void irq_register(int irq, void (*handler)(void))
{
    handlers[irq] = handler;
}

void irq_mask(int irq)
{
    uint16_t port = irq < 8 ? PIC1_DATA : PIC2_DATA;
    pic_write(port, inb(port) | (uint8_t)(1 << (irq & 7)));
}

void irq_unmask(int irq)
{
    uint16_t port = irq < 8 ? PIC1_DATA : PIC2_DATA;
    pic_write(port, inb(port) & (uint8_t)~(1 << (irq & 7)));
    if (irq >= 8)
        irq_unmask(IRQ_CASCADE);        /* Yoksa yardımcının sesi ana PIC'e ulaşmaz */
}

/* PIC bu hattı gerçekten işlemciye verdi mi? (ISR: In-Service Register) */
static bool in_service(int irq)
{
    uint16_t port = irq < 8 ? PIC1_COMMAND : PIC2_COMMAND;
    outb(port, PIC_READ_ISR);
    return inb(port) & (1 << (irq & 7));
}

/*
 * Vektör 32-47 geldiğinde çağrılır.
 *
 * Sahte kesme: hat, işlemci "hangisi?" diye sormadan önce düşerse PIC'in verecek
 * numarası kalmaz ve en düşük öncelikli olanı (7 ya da 15) söyler. ISR'de bit
 * görünmez. Buna EOI gönderilirse o sırada hizmette olan BAŞKA kesme bitmiş
 * sayılırdı; bu yüzden yok sayıyoruz.
 */
void irq_dispatch(int irq)
{
    if ((irq == 7 || irq == 15) && !in_service(irq)) {
        spurious_count++;
        if (irq == 15)                  /* Ana PIC sahte olduğunu bilmez: ona EOI gerekir */
            outb(PIC1_COMMAND, PIC_EOI);
        return;
    }

    irq_counts[irq]++;
    if (handlers[irq])
        handlers[irq]();

    /* EOI gitmezse PIC bu hattan bir daha kesme göndermez. */
    if (irq >= 8)
        outb(PIC2_COMMAND, PIC_EOI);
    outb(PIC1_COMMAND, PIC_EOI);
}

uint32_t arch_irq_count(int irq)
{
    return irq >= 0 && irq < IRQ_COUNT ? irq_counts[irq] : 0;
}

/* ---------------- Açılış testi ---------------- */

static volatile uint32_t test_calls;
static void test_handler(void) { test_calls++; }

/* "int n" komutu işlemciyi aygıt kesmesiyle aynı yoldan geçirir ama PIC'in haberi
 * olmaz: IRQ7/15 için bu tam bir sahte kesme, diğer hatlar için dağıtım testidir. */
bool arch_irq_selftest(void)
{
    uint32_t spurious = spurious_count;
    test_calls = 0;
    irq_register(5, test_handler);
    irq_register(7, test_handler);
    irq_register(15, test_handler);
    __asm__ volatile ("int %0" : : "i"(VECTOR_IRQ0 + 7) : "memory");
    __asm__ volatile ("int %0" : : "i"(VECTOR_IRQ0 + 15) : "memory");
    bool ignored = test_calls == 0 && spurious_count == spurious + 2;
    __asm__ volatile ("int %0" : : "i"(VECTOR_IRQ0 + 5) : "memory");
    bool delivered = test_calls == 1;
    irq_register(5, 0);
    irq_register(7, 0);
    irq_register(15, 0);
    irq_counts[5] = 0;                  /* Bu bir aygıt kesmesi değildi, sayılmasın */
    return ignored && delivered;
}
