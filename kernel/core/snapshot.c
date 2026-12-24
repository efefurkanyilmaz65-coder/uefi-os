/*
 * snapshot.c — Kayıt noktaları: nereye konur, nasıl geri yüklenir (snapshot.h).
 */
#include "snapshot.h"
#include "boot_info.h"
#include "demo.h"
#include "fbcon.h"
#include "string.h"
#include "timer.h"

/* 64 MiB üstü "hayalet" görevine ayrıldı. */
#define ARENA_LOW  (16ull << 20)
#define ARENA_HIGH (64ull << 20)

extern uint8_t __data_start[], __kernel_end[];  /* linker.ld */

/* Kayıtların listesi, kopyalanan bölgenin DIŞINDA durmalı: içinde olsaydı geçmişe
 * dönünce sonraki kayıtlar unutulurdu. */
struct arena {
    int capacity, count;
    uint32_t next_number;
    struct snapshot_trip trip;
    uint32_t *now_image;
    struct snapshot slots[SNAPSHOT_MAX];
};
static struct arena *arena;

size_t snapshot_size(void)
{
    return (size_t)(__kernel_end - __data_start);
}

/* 16-64 MiB arasındaki en büyük boş RAM parçasını bulup kayıt yerlerine böler. */
static bool arena_init(const struct boot_info *bi)
{
    uint64_t best = 0, best_len = 0;
    for (uint64_t i = 0; i < bi->mem_region_count; i++) {
        const struct mem_region *r = &bi->mem_map[i];
        uint64_t lo = r->base > ARENA_LOW ? r->base : ARENA_LOW;
        uint64_t end = r->base + r->length;
        uint64_t hi = end < ARENA_HIGH ? end : ARENA_HIGH;
        if (r->type == MEM_USABLE && hi > lo && hi - lo > best_len) {
            best = lo;
            best_len = hi - lo;
        }
    }

    const size_t image = SNAPSHOT_IMG_W * SNAPSHOT_IMG_H * sizeof(uint32_t);
    const size_t slot = snapshot_size() + image;
    const size_t header = 4096;
    if (best_len < header + image + slot)
        return false;

    arena = (struct arena *)(uintptr_t)best;
    memset(arena, 0, header);
    arena->capacity = (int)((best_len - header - image) / slot);
    if (arena->capacity > SNAPSHOT_MAX)
        arena->capacity = SNAPSHOT_MAX;
    for (int i = 0; i < arena->capacity; i++) {
        arena->slots[i].copy = (uint8_t *)arena + header + slot * (size_t)i;
        arena->slots[i].image = (uint32_t *)(arena->slots[i].copy + snapshot_size());
    }
    arena->now_image = (uint32_t *)((uint8_t *)arena + header + slot * (size_t)arena->capacity);
    return true;
}
_Static_assert(sizeof(struct arena) <= 4096, "arena başlığı bir sayfaya sığmalı");

/* Dolduysa en eski kaydın yerini en sona taşıyıp yeniden kullan. */
static struct snapshot *new_slot(void)
{
    if (arena->count < arena->capacity)
        return &arena->slots[arena->count++];
    struct snapshot oldest = arena->slots[0];
    memmove(&arena->slots[0], &arena->slots[1],
            sizeof(oldest) * (size_t)(arena->capacity - 1));
    arena->slots[arena->capacity - 1] = oldest;
    return &arena->slots[arena->capacity - 1];
}

enum snapshot_result snapshot_save(const struct boot_info *bi)
{
    if (!arena && !arena_init(bi))
        return SNAPSHOT_FAILED;

    struct snapshot *s = new_slot();
    s->number = ++arena->next_number;
    s->uptime_ms = timer_uptime_ms();
    s->cycles = arch_cycles();
    if (!arch_rtc_read(&s->wall))
        s->wall = (struct arch_datetime){ 0 };
    fbcon_thumbnail(s->image, SNAPSHOT_IMG_W, SNAPSHOT_IMG_H);

    s->copy_cycles = arch_cycles();
    if (arch_snapshot_save(s->copy, __data_start, snapshot_size(), &s->rsp))
        return SNAPSHOT_RESTORED;       /* Buraya gelecekten dönüldü */
    s->copy_cycles = arch_cycles() - s->copy_cycles;
    return SNAPSHOT_SAVED;
}

int snapshot_count(void)
{
    return arena ? arena->count : 0;
}

const struct snapshot *snapshot_get(int i)
{
    return &arena->slots[i];
}

uint32_t *snapshot_now_image(void)
{
    return arena->now_image;
}

const struct snapshot_trip *snapshot_last_trip(void)
{
    return &arena->trip;
}

size_t snapshot_changed_bytes(int i)
{
    const uint8_t *copy = arena->slots[i].copy;
    const uint8_t *skip = (const uint8_t *)demo_frame;
    size_t changed = 0;
    for (const uint8_t *p = __data_start; p < __kernel_end; p++) {
        if (p == skip)
            p += sizeof(uint32_t) * DEMO_MAX_W * DEMO_MAX_H;
        changed += *p != copy[p - __data_start];
    }
    return changed;
}

_Noreturn void snapshot_restore(int i)
{
    const struct snapshot *s = &arena->slots[i];
    arena->trip.uptime_ms = timer_uptime_ms();
    arena->trip.cycles = arch_cycles();
    arena->trip.saved_cycles = s->cycles;
    arena->trip.number = s->number;
    arena->trip.trips++;
    arch_snapshot_restore(__data_start, s->copy, snapshot_size(), s->rsp);
}
