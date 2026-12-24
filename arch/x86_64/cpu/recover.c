/*
 * recover.c — İstisnadan sonra çalışmaya devam etme (x86_64).
 *
 * İstisna olunca işlemci "nereye döneceğini" yığına (kesme çerçevesine) yazar. Hata
 * yapan komuta dönersek aynı hata sonsuza kadar sürer. Bu yüzden çerçevedeki dönüş
 * adresini değiştiriyoruz: iretq bizi hatanın olduğu yere değil kurtarma noktasına götürür.
 */
#include "arch.h"
#include "recover.h"
#include "x86_64.h"

/* recover.asm */
extern bool recover_call(void (*fn)(void *), void *arg);
extern const char recover_landing[];

uint64_t recover_rsp;                       /* recover.asm yazar; 0 = nokta yok */
static struct recover_report caught;

bool recover_catch(struct interrupt_frame *f)
{
    if (recover_rsp == 0)
        return false;                       /* Kimse beklemiyor: olağan hata ekranı */
    /* NMI ve makine denetimi donanım arızası, çift hata ise bozuk yığın demektir.
     * Bunlardan sonra devam etmek güvenli değil. */
    if (f->vector == 2 || f->vector == 8 || f->vector == 18)
        return false;

    caught.vector = f->vector;
    caught.error_code = f->error_code;
    caught.rip = f->rip;
    __asm__ volatile ("mov %%cr2, %0" : "=r"(caught.address));

    f->rip = (uint64_t)(uintptr_t)recover_landing;
    f->rsp = recover_rsp;
    recover_rsp = 0;                        /* Nokta tek kullanımlık */
    return true;
}

bool recover_try(void (*fn)(void *), void *arg, struct recover_report *report)
{
    uint64_t start = arch_cycles();
    if (!recover_call(fn, arg))
        return true;
    caught.cycles = arch_cycles() - start;
    *report = caught;
    return false;
}
