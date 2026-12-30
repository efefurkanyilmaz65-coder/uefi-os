/*
 * ac97.c — AC'97 ses kartı sürücüsü (yalnızca çalma, 48 kHz, 16 bit, stereo).
 *
 * PC hoparlörü yalnızca tek bir ton üretir; konuşma için ses kartı gerekir. Kart
 * sesi kendisi okur (DMA): biz örnekleri belleğe yazar, adreslerini bir listeye
 * koyarız, kart sırayla çalar ve nerede olduğunu register'larından söyler.
 *
 *   1) PCI yapılandırma alanı (port 0xCF8/0xCFC) taranır, ses kartı bulunur.
 *   2) BAR0 = karıştırıcı (ses düzeyi), BAR1 = DMA denetleyicisi (port adresleri).
 *   3) 32 girdilik halka: biz doldururuz, LVI "geçerli son girdi"yi gösterir.
 *
 * Kesme kullanılmaz; çalan komut arch_sound_space() ile düzenli olarak sorar.
 * Yeni bilgisayarlarda AC'97 yerine HD Audio bulunur; onu bu sürücü tanımaz.
 * Kaynak: Intel "AC '97 Component Specification 2.3" ve ICH veri sayfası, bölüm 14.
 */
#include <stdbool.h>
#include <stdint.h>
#include "arch.h"
#include "x86_64.h"

#define PCI_ADDRESS     0xCF8
#define PCI_DATA        0xCFC
#define PCI_COMMAND     0x04
#define PCI_IO_SPACE    0x1             /* Kart port adreslerine cevap versin */
#define PCI_BUS_MASTER  0x4             /* Kart RAM'i kendisi okuyabilsin (DMA) */
#define CLASS_AC97      0x0401          /* Sınıf 04 (çokluortam), alt sınıf 01 (ses) */

/* Karıştırıcı register'ları (BAR0) */
#define MIX_RESET       0x00
#define MIX_MASTER      0x02
#define MIX_PCM         0x18
/* DMA register'ları (BAR1): PCM çıkış kutusu 0x10'da başlar */
#define PO_LIST         0x10            /* Listenin adresi */
#define PO_CURRENT      0x14            /* CIV: çalınan girdi */
#define PO_LAST         0x15            /* LVI: geçerli son girdi */
#define PO_STATUS       0x16
#define PO_LEFT         0x18            /* PICB: girdide kalan örnek (iki kanal ayrı sayılır) */
#define PO_CONTROL      0x1B
#define GLOBAL_CONTROL  0x2C
#define CONTROL_RUN     0x01
#define CONTROL_RESET   0x02
#define STATUS_HALTED   0x01

#define ENTRIES 32
#define BLOCK   ARCH_SOUND_BLOCK

static struct { uint32_t address; uint16_t samples, flags; } list[ENTRIES] __attribute__((aligned(8)));
static int16_t buffers[ENTRIES][BLOCK][2] __attribute__((aligned(16)));

static uint16_t mixer, dma;
static uint32_t queued;                 /* Kuyruğa konan blok sayısı */
static uint32_t played;                 /* Kartın bitirdiği blok sayısı */
static bool running;

static uint32_t pci_read(uint32_t device, uint32_t offset)
{
    outl(PCI_ADDRESS, 0x80000000u | device | offset);
    return inl(PCI_DATA);
}

static void pci_write(uint32_t device, uint32_t offset, uint32_t value)
{
    outl(PCI_ADDRESS, 0x80000000u | device | offset);
    outl(PCI_DATA, value);
}

/* device: bus << 16 | aygıt << 11 | işlev << 8 */
static bool find_card(uint32_t *device)
{
    for (uint32_t d = 0; d < 0x1000000; d += 0x100)
        if ((pci_read(d, 0) & 0xFFFF) != 0xFFFF && pci_read(d, 0x08) >> 16 == CLASS_AC97) {
            *device = d;
            return true;
        }
    return false;
}

bool arch_sound_open(struct arch_sound_info *info)
{
    uint32_t device;
    if (!find_card(&device))
        return false;
    uint32_t bar0 = pci_read(device, 0x10), bar1 = pci_read(device, 0x14);
    if (!(bar0 & 1) || !(bar1 & 1) || !(bar0 & 0xFFFC) || !(bar1 & 0xFFFC))
        return false;                   /* Port adresi atanmamış */
    mixer = bar0 & 0xFFFC;
    dma = bar1 & 0xFFFC;
    /* Üst 16 bit durum register'ı: 1 yazılan bit silinir, o yüzden 0 yazılır. */
    pci_write(device, PCI_COMMAND,
              (pci_read(device, PCI_COMMAND) & 0xFFFF) | PCI_IO_SPACE | PCI_BUS_MASTER);

    outl(dma + GLOBAL_CONTROL, 0x2);    /* Kartı sıfırlamadan çıkar, kesme isteme */
    outw(mixer + MIX_RESET, 0);
    outw(mixer + MIX_MASTER, 0x0000);   /* 0 = en yüksek: değer, kaç adım kısılacağıdır */
    outw(mixer + MIX_PCM, 0x0808);      /* 8 = olduğu gibi (0 dB) */

    outb(dma + PO_CONTROL, CONTROL_RESET);
    uint64_t give_up = arch_cycles() + arch_cycles_per_second() / 10;
    while (inb(dma + PO_CONTROL) & CONTROL_RESET)
        if (arch_cycles() > give_up)
            return false;

    for (int i = 0; i < ENTRIES; i++) {
        list[i].address = (uint32_t)(uintptr_t)buffers[i];  /* Çekirdek 4 GiB'ın altında */
        list[i].samples = BLOCK * 2;
        list[i].flags = 0;
    }
    outl(dma + PO_LIST, (uint32_t)(uintptr_t)list);
    queued = played = 0;
    running = false;

    uint32_t id = pci_read(device, 0);
    info->vendor = id & 0xFFFF;
    info->device = id >> 16;
    info->bus = device >> 16;
    info->slot = device >> 11 & 31;
    info->mixer_port = mixer;
    info->dma_port = dma;
    return true;
}

/* Kartın bitirdiği blokları say. CIV 0-31 arasında döner; fark 32'ye göre alınır. */
static void update(void)
{
    if (!running)
        return;
    if (inw(dma + PO_STATUS) & STATUS_HALTED)
        played = queued;                /* Listenin sonuna geldi ve durdu */
    else {
        uint32_t done = (inb(dma + PO_CURRENT) - played) % ENTRIES;
        if (done < queued - played)     /* Kart yeniden başlarken CIV bir an geride kalabilir */
            played += done;
    }
}

/* Bir girdi hep boş kalır: LVI, kartın çaldığı girdiyi arkadan yakalamasın. */
int arch_sound_space(void)
{
    update();
    return (int)(ENTRIES - 1 - (queued - played));
}

void arch_sound_write(const int16_t samples[ARCH_SOUND_BLOCK])
{
    int16_t (*out)[2] = buffers[queued % ENTRIES];
    for (int i = 0; i < BLOCK; i++)
        out[i][0] = out[i][1] = samples[i];
    __asm__ volatile ("" : : : "memory");   /* Kart okumadan önce hepsi RAM'de olsun */
    outb(dma + PO_LAST, queued % ENTRIES);
    queued++;
    if (!running) {
        running = true;
        outb(dma + PO_CONTROL, CONTROL_RUN);
    }
}

uint64_t arch_sound_position(void)
{
    update();
    if (played == queued)
        return (uint64_t)played * BLOCK;
    uint32_t left = inw(dma + PO_LEFT) / 2;
    return (uint64_t)played * BLOCK + (left < BLOCK ? BLOCK - left : 0);
}

void arch_sound_close(void)
{
    outb(dma + PO_CONTROL, 0);          /* Önce DMA dursun, sonra bellek başkasının olabilir */
    outb(dma + PO_CONTROL, CONTROL_RESET);
    running = false;
}
