/*
 * gdt.c — Kendi GDT'miz ve TSS'imiz (x86_64).
 *
 * GDT (Global Descriptor Table), işlemcinin "segment" tanımlarını tutan tablodur.
 * 64 bit modda segmentlerin taban ve sınırı neredeyse hiç kullanılmaz; ama işlemci
 * yine de iki şey için GDT'ye bakar:
 *   1) CS'deki seçici: kodun hangi ayrıcalık halkasında (0 = çekirdek) ve 64 bit
 *      modda mı çalıştığı.
 *   2) TSS: kesme geldiğinde hangi yığına geçileceği (IST, aşağıda).
 *
 * Neden kendi GDT'miz? ExitBootServices'ten sonra işlemci hâlâ bellenimin (OVMF)
 * GDT'sini kullanıyor. O tablo "Boot reclaimable" bellekte duruyor ve biz o bölgeyi
 * ileride başka işe kullanacağız. Ayrıca bellenimin seçici numaralarını bilmiyoruz;
 * IDT girdileri doğru bir kod seçicisi ister. Kendi tablomuzla ikisi de bizim kontrolümüzde.
 */
#include <stdint.h>
#include "x86_64.h"

/* TSS (Task State Segment), 64 bit modda yalnızca yığın adreslerini tutar.
 * Düzeni Intel SDM Cilt 3A, Bölüm 8.7'deki gibi; derleyici boşluk eklemesin diye packed. */
struct __attribute__((packed)) tss {
    uint32_t reserved0;
    uint64_t rsp[3];        /* Halka 3'ten 0'a geçerken kullanılacak yığınlar (jail.c) */
    uint64_t reserved1;
    uint64_t ist[7];        /* Interrupt Stack Table: IDT girdisi isterse bu yığınlara geçilir */
    uint64_t reserved2;
    uint16_t reserved3;
    uint16_t iomap_base;    /* I/O izin haritası yok: TSS'in boyutu = harita yok demek */
};
_Static_assert(sizeof(struct tss) == 104, "TSS 104 bayt olmali");

/*
 * Çift hata (#DF) yığını. #DF çoğunlukla yığın bozulduğunda olur (ör. yığın taşması).
 * O anda bozuk yığını kullanmaya devam edersek işlemci üçüncü kez hata verir ve kendini
 * sıfırlar (triple fault); ekranda hiçbir şey göremeyiz. IST1'e ayrı bir yığın verip
 * IDT'de #DF'yi ona yönlendiriyoruz, böylece hata ekranı her durumda çizilebiliyor.
 */
#define DF_STACK_SIZE 8192
static uint8_t df_stack[DF_STACK_SIZE] __attribute__((aligned(16)));

/* Halka 3'teki program kesilince işlemci bu yığına geçer; programın yığınına güvenilmez. */
static uint8_t ring0_stack[8192] __attribute__((aligned(16)));

static struct tss tss __attribute__((aligned(16)));

/* 7 sekizli: boş, çekirdek kodu ve verisi, TSS (64 bit modda 2 sekizli), kullanıcı verisi ve kodu. */
static uint64_t gdt[7] __attribute__((aligned(16)));

/*
 * Kod ve veri tanımlayıcıları. Bir tanımlayıcının bitleri (Intel SDM 3A, 3.4.5):
 *   bit 40-47 erişim baytı: P(47)=1 var, DPL(45-46)=0 halka 0, S(44)=1 kod/veri,
 *             tip: kod için 0xA (çalıştır + oku), veri için 0x2 (oku + yaz)
 *   bit 52-55 bayraklar  : L(53)=1 64 bit kod, G(55)=1 sınır 4 KiB birimiyle
 * Taban ve sınır 64 bit modda yok sayılır; yine de "tam aralık" yazıyoruz.
 */
#define GDT_CODE64 0x00AF9A000000FFFFull   /* erişim 0x9A, bayrak 0xA (G + L) */
#define GDT_DATA   0x00CF92000000FFFFull   /* erişim 0x92, bayrak 0xC (G + D/B) */
#define GDT_RING3  0x0000600000000000ull   /* DPL = 3: kullanıcı kipi */

/* TSS tanımlayıcısı 16 bayttır: taban adresi 64 bit olduğu için iki sekizliye yayılır. */
static void set_tss_descriptor(uint64_t base, uint32_t limit)
{
    uint64_t low = 0;
    low |= (uint64_t)(limit & 0xFFFF);
    low |= (base & 0xFFFFFFull) << 16;         /* taban bit 0-23  */
    low |= (uint64_t)0x89 << 40;               /* P=1, tip 9 = kullanılabilir 64 bit TSS */
    low |= (uint64_t)((limit >> 16) & 0xF) << 48;
    low |= ((base >> 24) & 0xFFull) << 56;     /* taban bit 24-31 */
    gdt[3] = low;
    gdt[4] = base >> 32;                       /* taban bit 32-63 */
}

void gdt_init(void)
{
    tss.ist[0] = (uint64_t)(uintptr_t)(df_stack + DF_STACK_SIZE);   /* IST1; yığın aşağı büyür */
    tss.rsp[0] = (uint64_t)(uintptr_t)(ring0_stack + sizeof ring0_stack);
    tss.iomap_base = sizeof(struct tss);

    gdt[0] = 0;                 /* İlk girdi her zaman boş olmalı (seçici 0 = "yok") */
    gdt[1] = GDT_CODE64;        /* 0x08 */
    gdt[2] = GDT_DATA;          /* 0x10 */
    set_tss_descriptor((uint64_t)(uintptr_t)&tss, sizeof(struct tss) - 1);   /* 0x18 */
    gdt[5] = GDT_DATA | GDT_RING3;      /* 0x28 */
    gdt[6] = GDT_CODE64 | GDT_RING3;    /* 0x30 */

    struct __attribute__((packed)) { uint16_t limit; uint64_t base; } gdtr = {
        sizeof(gdt) - 1, (uint64_t)(uintptr_t)gdt
    };

    /*
     * 1) lgdt: işlemciye yeni tablonun adresini ver.
     * 2) CS'yi yeniden yükle. CS'ye "mov" ile yazılamaz; bunun yolu bir uzak dönüş
     *    (lretq): yığına önce yeni CS'yi, sonra dönülecek adresi itip lretq çalıştırırız.
     * 3) Veri segment register'larına yeni veri seçicisini yaz. FS ve GS'yi sıfırlıyoruz.
     * 4) ltr: TSS'in seçicisini görev register'ına yükle (IST bundan sonra çalışır).
     */
    __asm__ volatile (
        "lgdt %0\n\t"
        "pushq %[cs]\n\t"
        "leaq 1f(%%rip), %%rax\n\t"
        "pushq %%rax\n\t"
        "lretq\n"
        "1:\n\t"
        "movw %[ds], %%ax\n\t"
        "movw %%ax, %%ds\n\t"
        "movw %%ax, %%es\n\t"
        "movw %%ax, %%ss\n\t"
        "xorl %%eax, %%eax\n\t"
        "movw %%ax, %%fs\n\t"
        "movw %%ax, %%gs\n\t"
        "movw %[tss], %%ax\n\t"
        "ltr %%ax\n\t"
        :
        : "m"(gdtr), [cs] "i"(GDT_KERNEL_CODE), [ds] "i"(GDT_KERNEL_DATA), [tss] "i"(GDT_TSS)
        : "rax", "memory");
}
