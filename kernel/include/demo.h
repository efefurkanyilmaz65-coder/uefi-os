/*
 * demo.h — Grafik gösterimleri (kernel/demo/).
 *
 * Bunlar çekirdeğin çalışması için gerekli değil; sunumda "işlemci ekranı
 * kendi başına nasıl çiziyor" sorusunu canlı göstermek için var.
 */
#ifndef KERNEL_DEMO_H
#define KERNEL_DEMO_H

#include <stdint.h>

/* Demoların ortak çizim tamponu (kernel/demo/canvas.c). Ekran daha büyükse
 * görüntü ortalanır. Pikseller 0x00RRGGBB, bir satır DEMO_MAX_W piksel. */
#define DEMO_MAX_W 1280
#define DEMO_MAX_H 800
extern uint32_t demo_frame[DEMO_MAX_W * DEMO_MAX_H];

/* Ekranda dönen 3D kar tanesi. Esc'ye basılınca konsolu geri çizip döner.
 * Klavye ve TSC kullanır; zamanlayıcı kesmesi gerektirmez. */
void snowflake_demo(void);

/* Piyano: klavye piyano tuşu olur, PC hoparlöründen (PIT kanal 2) ses çıkar.
 * Port yazmalarını, ham tuş kodlarını ve PIT çıkışından geri ölçülen frekansı
 * gösterir. Esc'ye basılınca hoparlörü susturur, konsolu geri çizip döner. */
void piano_demo(void);

/* Böcek Avı: devre kartı arenasında küçük bir oyun. WASD ile yürünür, ok
 * tuşlarıyla sekiz yöne ateş edilir. Aynı anda basılı tuşları ham tuş
 * kodlarından izler, TSC ile 60 adım/sn ilerler, PC hoparlöründen ses çalar.
 * Esc'ye basılınca hoparlörü susturur, konsolu geri çizip döner. */
void bughunt_demo(void);

/* Konuş: ses kartından bir kayıt çalar, ekrandaki yüz konuşur. Enter
 * yeniden konuşturur, Esc konsola döner. */
void talk_demo(void);

#endif /* KERNEL_DEMO_H */
