/*
 * smp.c — Diğer çekirdekleri uyandırma ve işi paylaştırma (x86_64, smp.h).
 *
 * Çekirdekler birbirine yerel APIC üzerinden kesme (IPI) gönderir. Uyandırma sırası:
 *   INIT  : "sıfırlan ve bekle"
 *   SIPI  : "şu sayfadaki koddan başla" (sayfa numarası kesmenin içinde gider)
 * Kaynak: Intel SDM Cilt 3A, 9.4.4 "MP Initialization Example".
 */
#include <stddef.h>
#include "acpi.h"
#include "arch.h"
#include "boot_info.h"
#include "smp.h"
#include "string.h"
#include "timer.h"
#include "x86_64.h"

#define AP_STACK_SIZE 8192
#define ICR_INIT      0x4500
#define ICR_STARTUP   0x4600        /* Alt 8 bit: başlangıç sayfası */

/* ap_start.asm */
extern const uint8_t ap_trampoline[], ap_trampoline_end[], ap_settings[];
extern uint64_t ap_stack;
extern uint32_t ap_index;
void ap_main(int core);

static uint8_t stacks[SMP_MAX_CORES][AP_STACK_SIZE] __attribute__((aligned(16)));
static uint32_t ids[SMP_MAX_CORES];         /* APIC numaraları, ids[0] = ana çekirdek */
static int core_count;
static uint64_t start_page;                 /* 1 MiB altındaki boş sayfa, 0 = yok */

/* İş ilanı. Ana çekirdek işi yazıp ilan numarasını artırır; diğerleri numarayı izler. */
static struct {
    void (*fn)(int core);
    int cores;
    uint32_t number;
    int done;                               /* Kaç yardımcı bitirdi */
} job;
static bool awake[SMP_MAX_CORES];

int smp_detect(const struct boot_info *bi)
{
    uint32_t self = apic_id();
    core_count = acpi_list_cpus(bi->acpi_rsdp, ids, SMP_MAX_CORES);
    if (core_count == 0)
        core_count = 1;
    /* Listede kendimizi bulup başa al. */
    for (int i = 1; i < core_count; i++)
        if (ids[i] == self)
            ids[i] = ids[0];
    ids[0] = self;

    start_page = 0;
    for (uint64_t i = 0; i < bi->mem_region_count; i++) {
        const struct mem_region *r = &bi->mem_map[i];
        uint64_t page = r->base ? r->base : 4096;       /* 0. sayfayı kullanma */
        if (r->type == MEM_USABLE && page + 4096 <= r->base + r->length && page + 4096 <= 0xA0000)
            start_page = page;
    }
    return core_count;
}

uint32_t smp_apic_id(int core)
{
    return ids[core];
}

/* Uyandırma kodunu ilk 1 MiB'a kopyalar ve ana çekirdeğin ayarlarını içine yazar. */
static void place_trampoline(void)
{
    uint64_t cr0, cr3, cr4;
    __asm__ volatile ("mov %%cr0, %0" : "=r"(cr0));
    __asm__ volatile ("mov %%cr3, %0" : "=r"(cr3));
    __asm__ volatile ("mov %%cr4, %0" : "=r"(cr4));

    uint8_t *page = (uint8_t *)(uintptr_t)start_page;
    memcpy(page, ap_trampoline, (size_t)(ap_trampoline_end - ap_trampoline));
    uint32_t values[4] = {
        (uint32_t)cr4 & 0x16A0,                 /* PAE, PGE, SSE bitleri, LA57 */
        (uint32_t)cr3,
        (uint32_t)rdmsr(0xC0000080) & 0x900,    /* EFER: LME ve NXE */
        (uint32_t)cr0,
    };
    uint8_t *settings = page + (ap_settings - ap_trampoline);
    memcpy(settings, values, sizeof values);
    __asm__ volatile ("sgdt %0" : "=m"(*(uint8_t (*)[10])(settings + 16)));
    page_make_executable(start_page);
}

static bool wait_awake(int core, uint32_t ms)
{
    uint64_t end = arch_cycles() + arch_cycles_per_second() / 1000 * ms;
    while (!__atomic_load_n(&awake[core], __ATOMIC_ACQUIRE))
        if (arch_cycles() > end)
            return false;
    return true;
}

bool smp_wake(int core, uint64_t *cycles)
{
    uint64_t cr3;
    __asm__ volatile ("mov %%cr3, %0" : "=r"(cr3));
    if (!start_page || cr3 >> 32)               /* 16 bit kod yalnızca 32 bitlik CR3 yazabilir */
        return false;
    place_trampoline();
    ap_index = (uint32_t)core;
    ap_stack = (uint64_t)(uintptr_t)stacks[core] + AP_STACK_SIZE;

    apic_send_ipi(ids[core], ICR_INIT);
    timer_sleep_ms(10);
    uint64_t start = arch_cycles();
    apic_send_ipi(ids[core], ICR_STARTUP | (uint32_t)(start_page >> 12));
    /* Kural: ilk SIPI kaçarsa bir kez daha gönder. */
    if (!wait_awake(core, 50)) {
        apic_send_ipi(ids[core], ICR_STARTUP | (uint32_t)(start_page >> 12));
        if (!wait_awake(core, 200))
            return false;
    }
    *cycles = arch_cycles() - start;
    return true;
}

/* Uyanan çekirdek ap_start.asm'den buraya gelir. Kesmeleri hep kapalıdır; iş ilanlarını
 * bekler. fn boşsa "uyu" demektir. */
void ap_main(int core)
{
    idt_load();                                 /* Hata yaparsa bizim hata ekranımız çıksın */
    uint32_t seen = __atomic_load_n(&job.number, __ATOMIC_ACQUIRE);
    __atomic_store_n(&awake[core], true, __ATOMIC_RELEASE);
    for (;;) {
        uint32_t number;
        while ((number = __atomic_load_n(&job.number, __ATOMIC_ACQUIRE)) == seen)
            __asm__ volatile ("pause");
        seen = number;
        if (!job.fn)
            break;
        if (core < job.cores) {
            job.fn(core);
            __atomic_fetch_add(&job.done, 1, __ATOMIC_ACQ_REL);
        }
    }
    __atomic_store_n(&awake[core], false, __ATOMIC_RELEASE);
    arch_halt();                                /* Yeni bir INIT gelene kadar uyur */
}

static void post(void (*fn)(int), int cores)
{
    job.fn = fn;
    job.cores = cores;
    job.done = 0;
    /* RELEASE: yukarıdaki yazmalar, numaranın arttığını gören herkese görünür olsun. */
    __atomic_fetch_add(&job.number, 1, __ATOMIC_RELEASE);
}

void smp_run(void (*fn)(int core), int cores)
{
    post(fn, cores);
    fn(0);                                      /* Ana çekirdek de çalışır */
    while (__atomic_load_n(&job.done, __ATOMIC_ACQUIRE) < cores - 1)
        __asm__ volatile ("pause");
}

void smp_sleep(void)
{
    post(NULL, 0);
    for (int i = 1; i < core_count; i++)
        while (__atomic_load_n(&awake[i], __ATOMIC_ACQUIRE))
            __asm__ volatile ("pause");
}
