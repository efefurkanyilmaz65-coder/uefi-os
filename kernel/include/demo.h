/*
 * demo.h — Grafik gösterimleri (kernel/demo/).
 *
 * Bunlar çekirdeğin çalışması için gerekli değil; sunumda "işlemci ekranı
 * kendi başına nasıl çiziyor" sorusunu canlı göstermek için var.
 */
#ifndef KERNEL_DEMO_H
#define KERNEL_DEMO_H

/* Ekranda dönen 3D kar tanesi. Esc'ye basılınca konsolu geri çizip döner.
 * Klavye ve TSC kullanır; zamanlayıcı kesmesi gerektirmez. */
void snowflake_demo(void);

#endif /* KERNEL_DEMO_H */
