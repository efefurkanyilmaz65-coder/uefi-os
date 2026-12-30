/*
 * arch.h — Mimariye özel kodun ortak kernel koduna sunduğu arayüz.
 *
 * Ortak kernel (kernel/) donanıma YALNIZCA bu fonksiyonlar üzerinden dokunur;
 * port I/O, MMIO, özel register, inline asm gibi detaylar arch/<mimari>/
 * altındaki uygulamada kalır. Yeni bir mimari eklemek = bu dosyadaki
 * fonksiyonları o mimari için yazmak.
 *   x86_64: arch/x86_64/  ·  aarch64 (ileride): arch/aarch64/
 */
#ifndef KERNEL_ARCH_H
#define KERNEL_ARCH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* En erken donanım hazırlığı (kprintf'ten önce çağrılır): debug seri portu vb. */
void arch_early_init(void);

/* Temel debug kanalına tek bayt yaz (x86_64: COM1 · aarch64: PL011 UART).
 * Satır sonu dönüşümü (\n → \r\n) burada değil, konsol katmanında yapılır. */
void arch_serial_putc(char c);

/* Kesmeleri kapatıp işlemciyi kalıcı olarak durdurur. Geri dönmez. */
_Noreturn void arch_halt(void);

/* Klavye denetleyicisini hazırlar (x86_64: PS/2, 8042). Denetleyici cevap
 * vermezse false döner. */
bool arch_kbd_init(void);

/* Yoklama: bekleyen bir tuş kodu varsa *scancode'a yazar ve true döner. Baytları
 * kesme getiriyorsa (olağan durum) porta dokunmaz ve hep false döner. */
bool arch_kbd_poll(uint8_t *scancode);

struct arch_datetime {
    uint16_t year;
    uint8_t month, day, hour, minute, second;
};

/* Donanım saatini okur. Okuma başarısızsa false döner. */
bool arch_rtc_read(struct arch_datetime *out);

/* ---------------- Kesmeler (sahibi: Efe, görevler E1-E7) ---------------- */

/* İşlemcinin kesme altyapısını kurar: x86_64'te GDT, IDT, PIC, PIT.
 * kernel_main bunu klavyeden ve komut satırından ÖNCE bir kez çağırır.
 * Döndüğünde kesmeler açıktır; PIT çalışmıyorsa kapalı kalır ve timer_hz() 0 olur. */
void arch_interrupts_init(void);

/* Bir sonraki kesmeye kadar işlemciyi uyutur (x86_64: hlt).
 * Kesmeler henüz kapalıysa uyumaz (uyursa hiç uyanmazdı); çok kısa
 * bekleyip döner. Bu yüzden boşta bekleyen döngüler bunu güvenle çağırabilir. */
void arch_wait_for_interrupt(void);

/* Bilgisayarı yeniden başlatır. Geri dönmez. */
_Noreturn void arch_reboot(void);

/* int3 (kesme noktası) çalıştırır. İstisna işleyicisi sayacı artırıp geri döner;
 * açılış testi "istisna yakalandı ve kaldığı yerden devam edildi" mi diye bakar. */
void arch_breakpoint(void);
uint32_t arch_breakpoint_count(void);

/* Donanım kesmesi dağıtımını sınar: kayıtlı fonksiyon çağrılıyor mu, sahte
 * kesmeler (x86_64: IRQ7/15) yok sayılıyor mu? */
bool arch_irq_selftest(void);

/* Açılıştan beri bu hattan (x86_64: IRQ 0-15) gelen kesme sayısı. */
uint32_t arch_irq_count(int irq);

/* Gösterim için bilerek istisna üretir: "de" sıfıra bölme, "ud" geçersiz komut,
 * "gp" genel koruma, "pf" sayfa hatası, "bp" kesme noktası (devam edilir).
 * make run CRASH=ud gibi kullanılır. */
void arch_crash_test(const char *kind);

/* Adres sayfa tablosunda var mı? Yoksa okumak sayfa hatası üretir. */
bool arch_address_mapped(uint64_t address);

/* region'daki size baytı copy'ye yazar; yığın da bölgenin içinde olabilir. Çağıran
 * register'ları da saklar. Bir kez false döner; sonra her arch_snapshot_restore
 * çağrısında AYNI YERDEN bir kez daha, bu kez true ile döner. */
bool arch_snapshot_save(void *copy, const void *region, size_t size, uint64_t *saved_rsp)
    __attribute__((returns_twice));
_Noreturn void arch_snapshot_restore(void *region, const void *copy, size_t size, uint64_t rsp);

/* Nerede çalışıyoruz? "gerçek bilgisayar", "QEMU (yazılım emülasyonu)" ... (x86_64: cpuid) */
const char *arch_machine_name(void);

/* İşlemcinin serbest çalışan sayacı (x86_64: rdtsc). Süre ölçmek için iki okuma
 * arasındaki fark arch_cycles_per_second()'a bölünür. Zamanlayıcı (E5) kesmesi
 * gerektirmez; animasyon ve ölçüm için kullanılır. */
uint64_t arch_cycles(void);

/* arch_cycles'ın saniyede kaç arttığı. İlk çağrıda ~10 ms ölçülür (x86_64: PIT
 * kanal 2 ile, yoklamayla), sonra hep aynı değer döner. */
uint64_t arch_cycles_per_second(void);

/* PC hoparlörü (x86_64: PIT kanal 2, kare dalga). Frekans yüzde bir Hz
 * cinsindendir (44000 = 440 Hz); kesirli notalar da doğru çıkar.
 * arch_speaker_tone sesi başlatır ve kullanılan PIT bölenini döndürür
 * (gerçek frekans = 1193182 / bölen). 0 verilirse susar. */
uint32_t arch_speaker_tone(uint32_t centi_hz);
uint32_t arch_speaker_divisor(uint32_t centi_hz);  /* Ses çıkarmadan yalnızca hesaplar */
void arch_speaker_off(void);

/* Hoparlör sinyalinin o anki seviyesi (x86_64: port 0x61 bit 5, PIT kanal 2
 * çıkışı). Yazılan frekansın gerçekten üretildiğini ölçmek için okunur. */
bool arch_speaker_level(void);

/* Son arch_speaker_tone çağrısının yaptığı port yazmaları, sırayla (gösterim
 * için: hangi porta hangi bayt). Kaç tane yazıldığını döndürür. */
struct arch_io_write { uint16_t port; uint8_t value; };
int arch_speaker_trace(struct arch_io_write *out, int max);

/* Ses kartı (x86_64: AC'97). Tek kanal, 48 kHz, 16 bit örnekler bloklar hâlinde
 * kuyruğa konur; kart kendisi okuyup çalar. */
#define ARCH_SOUND_RATE  48000
#define ARCH_SOUND_BLOCK 1024               /* Bir bloktaki örnek: ~21 ms */

struct arch_sound_info {
    uint16_t vendor, device;                /* PCI kimliği */
    uint8_t bus, slot;
    uint16_t mixer_port, dma_port;
};

bool arch_sound_open(struct arch_sound_info *info);     /* Kart yoksa false */
int arch_sound_space(void);                 /* Kuyrukta yer olan blok sayısı */
void arch_sound_write(const int16_t samples[ARCH_SOUND_BLOCK]);
uint64_t arch_sound_position(void);         /* Kartın şu ana kadar çaldığı örnek */
void arch_sound_close(void);

#endif /* KERNEL_ARCH_H */
