/*
 * idt.c — Kesme tanımlayıcı tablosu (IDT, x86_64).
 *
 * IDT, her kesme ya da istisna numarası (vektör, 0-255) için "bu olunca nereye
 * atlanacak" bilgisini tutan tablodur. 0-31 arası işlemcinin kendi istisnalarına
 * ayrılmıştır (sıfıra bölme, sayfa hatası...). 32 ve sonrası donanım kesmeleri
 * içindir: 32-47, PIC'in ilettiği IRQ 0-15 (drivers/pic.c).
 *
 * Bellenimin IDT'si de GDT gibi "Boot reclaimable" bellekte ve onun işleyicileri
 * ExitBootServices'ten sonra çalışacağının garantisi yok. Bu yüzden kendimizinkini kuruyoruz.
 */
#include <stdbool.h>
#include <stdint.h>
#include "x86_64.h"

/* Bir IDT girdisi 16 bayttır (Intel SDM 3A, 6.14.1). İşleyicinin 64 bitlik adresi
 * üç parçaya bölünmüş olarak saklanır. */
struct __attribute__((packed)) idt_entry {
    uint16_t offset_low;    /* adres bit 0-15  */
    uint16_t selector;      /* işleyici çalışırken CS'ye yüklenecek seçici */
    uint8_t  ist;           /* 0 = yığın değişmesin, 1-7 = TSS'teki IST yığınına geç */
    uint8_t  type_attr;     /* P (var), DPL (halka), tip (kesme kapısı / tuzak kapısı) */
    uint16_t offset_mid;    /* adres bit 16-31 */
    uint32_t offset_high;   /* adres bit 32-63 */
    uint32_t reserved;
};
_Static_assert(sizeof(struct idt_entry) == 16, "IDT girdisi 16 bayt olmali");

/*
 * 0x8E = P=1, DPL=0, tip 0xE "64 bit kesme kapısı". Kesme kapısından girilince işlemci
 * kesmeleri kendiliğinden kapatır (IF=0); işleyici bitene kadar başka kesme araya girmez.
 */
#define IDT_INTERRUPT_GATE 0x8E
#define IST_DOUBLE_FAULT   1        /* gdt.c'deki tss.ist[0] */
#define VECTOR_DOUBLE_FAULT 8
#define ISR_COUNT          (VECTOR_IRQ0 + 16)   /* 32 istisna + 16 IRQ */

static struct idt_entry idt[256] __attribute__((aligned(16)));

/* isr.asm'de: giriş kodlarının adresleri */
extern const uint64_t isr_table[ISR_COUNT];
extern void isr_apic_spurious(void);

static void set_gate(int vector, uint64_t handler, uint8_t ist)
{
    idt[vector].offset_low  = (uint16_t)handler;
    idt[vector].selector    = GDT_KERNEL_CODE;
    idt[vector].ist         = ist;
    idt[vector].type_attr   = IDT_INTERRUPT_GATE;
    idt[vector].offset_mid  = (uint16_t)(handler >> 16);
    idt[vector].offset_high = (uint32_t)(handler >> 32);
    idt[vector].reserved    = 0;
}

void idt_init(void)
{
    for (int v = 0; v < ISR_COUNT; v++)
        set_gate(v, isr_table[v], v == VECTOR_DOUBLE_FAULT ? IST_DOUBLE_FAULT : 0);
    set_gate(VECTOR_APIC_SPURIOUS, (uint64_t)(uintptr_t)isr_apic_spurious, 0);
    /* Kalanlar boş (P=0). Beklenmedik bir vektör gelirse işlemci "olmayan girdi" için
     * #GP üretir ve hata ekranında görürüz. */
    idt_load();
}

void idt_load(void)
{
    struct __attribute__((packed)) { uint16_t limit; uint64_t base; } idtr = {
        sizeof(idt) - 1, (uint64_t)(uintptr_t)idt
    };
    __asm__ volatile ("lidt %0" : : "m"(idtr) : "memory");
}

/* isr.asm'deki ortak koddan her kesme ve istisnada çağrılır. */
void interrupt_dispatch(struct interrupt_frame *f)
{
    bool user = (f->cs & 3) == 3;   /* CS'nin alt iki biti: kesilen kodun halkası */
    if (f->vector >= VECTOR_IRQ0)
        irq_dispatch((int)(f->vector - VECTOR_IRQ0));
    else if (!user || f->vector == 2 || f->vector == 8 || f->vector == 18)
        exception_dispatch(f);      /* NMI, çift hata ve donanım arızası programın suçu değil */
    if (user)
        jail_interrupt(f);
}
