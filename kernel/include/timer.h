/*
 * timer.h — Zaman sayacı (mimariden bağımsız, sahibi: Efe).
 *
 * Donanım zamanlayıcısı (x86_64: PIT, görev E5) her kesmede timer_tick()
 * çağırır; geri kalan herkes yalnızca okur. Zamanlayıcı kurulana kadar
 * (ya da PIT'i çalışmayan bir bilgisayarda) timer_hz() 0 döner: "zaman bilgisi yok" demektir, çağıranlar buna
 * göre davranmalı (ör. uptime komutu "zamanlayıcı yok" yazar).
 */
#ifndef KERNEL_TIMER_H
#define KERNEL_TIMER_H

#include <stdint.h>

/* Zamanlayıcı kurulunca bir kez çağrılır: saniyedeki tik sayısı (ör. 100). */
void timer_set_hz(uint32_t hz);

/* Her zamanlayıcı kesmesinde bir kez çağrılır (kesme içinden). */
void timer_tick(void);

/* Açılıştan (zamanlayıcının kurulmasından) beri geçen tik sayısı. */
uint64_t timer_ticks(void);

/* Saniyedeki tik sayısı; zamanlayıcı yoksa 0. */
uint32_t timer_hz(void);

/* Açılıştan beri geçen süre, milisaniye; zamanlayıcı yoksa 0. */
uint64_t timer_uptime_ms(void);

/* En az ms milisaniye bekler; beklerken işlemci kesmeye kadar uyur.
 * Zamanlayıcı yoksa beklemeden döner. */
void timer_sleep_ms(uint32_t ms);

#endif /* KERNEL_TIMER_H */
