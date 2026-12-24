/*
 * snapshot.h — Çekirdeğin durumunu saklama ve geri yükleme.
 *
 * Çekirdeğin değiştirebildiği her şey (.data, .bss, yığın) linker.ld'nin çizdiği tek
 * bölgede durur. Kayıt = bu bölgenin 16-64 MiB arasındaki boş RAM'e kopyası.
 */
#ifndef KERNEL_SNAPSHOT_H
#define KERNEL_SNAPSHOT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "arch.h"

struct boot_info;

#define SNAPSHOT_MAX   8        /* Yer yeterse; dolunca en eskisinin üstüne yazılır */
#define SNAPSHOT_IMG_W 640      /* Kayıt anındaki ekranın küçük resmi */
#define SNAPSHOT_IMG_H 400

struct snapshot {
    uint32_t number;            /* 1, 2, 3... kayıt sırası */
    uint64_t uptime_ms;         /* Kayıt anında çekirdeğin saati */
    uint64_t cycles;            /* Kayıt anında TSC (geri sarılamaz) */
    struct arch_datetime wall;  /* Kayıt anında donanım saati */
    uint64_t copy_cycles;       /* Kopyalamanın kendisi kaç TSC adımı sürdü */
    uint64_t rsp;
    uint8_t *copy;              /* Bölgenin kopyası */
    uint32_t *image;            /* SNAPSHOT_IMG_W x SNAPSHOT_IMG_H, 0x00RRGGBB */
};

enum snapshot_result { SNAPSHOT_FAILED, SNAPSHOT_SAVED, SNAPSHOT_RESTORED };

/* Şu anı kaydeder. İki kez dönebilir: hemen SNAPSHOT_SAVED ile, sonra bu kayda
 * her dönülüşünde SNAPSHOT_RESTORED ile. RAM'de yer yoksa SNAPSHOT_FAILED. */
enum snapshot_result snapshot_save(const struct boot_info *bi);

/* Kayıt sayısı ve i. kayıt (0 = en eski). */
int snapshot_count(void);
const struct snapshot *snapshot_get(int i);
size_t snapshot_size(void);

/* "Şimdi"nin küçük resmi için yer (kayıtlarla aynı boyutta, bölgenin dışında). */
uint32_t *snapshot_now_image(void);

/* i. kayıttan bu yana değişmiş bayt sayısı (çizim tamponu demo_frame hariç). */
size_t snapshot_changed_bytes(int i);

/* Geri yüklemeden hemen önce ve dönüşte okunur: hangi andan, ne zaman ayrıldık?
 * Kayıt bölgesinin dışında durduğu için geri yükleme bunu silmez. */
struct snapshot_trip { uint64_t uptime_ms, cycles, saved_cycles; uint32_t number, trips; };
const struct snapshot_trip *snapshot_last_trip(void);

/* i. kayda döner. Bu çağrıdan sonraki satır hiç çalışmaz. */
_Noreturn void snapshot_restore(int i);

#endif /* KERNEL_SNAPSHOT_H */
