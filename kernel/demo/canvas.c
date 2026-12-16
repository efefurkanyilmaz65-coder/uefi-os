/*
 * canvas.c — Grafik gösterimlerinin ortak çizim tamponu.
 *
 * Her demo kendi 4 MiB'lık tamponunu ayırsaydı çekirdek her yeni demoyla
 * büyürdü. Demolar aynı anda çalışmadığı için tek tamponu paylaşıyorlar.
 */
#include <stdint.h>
#include "demo.h"

uint32_t demo_frame[DEMO_MAX_W * DEMO_MAX_H];  /* 0x00RRGGBB, ~4 MiB (.bss) */
