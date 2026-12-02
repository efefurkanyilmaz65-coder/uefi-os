# Aşama 5, Adım 2: Ortak arayüz

**Tarih:** 02.12.2026
**Kimler için:** Efe ve Eylem
**Hedef:** İki iş hattının (kesmeler / klavye ve komut satırı) birbirini hangi
fonksiyonlarla çağıracağını sabitlemek. Ekranda bir değişiklik yok; sistem
adım 1'deki gibi tuş kodlarını basıyor, ama artık baytlar bir kuyruktan geçiyor.

---

## 1. Ne değişti?

| Dosya | Durum | Ne yapıyor |
|---|---|---|
| `kernel/include/keyboard.h` | değişti | Kuyruk fonksiyonları ve Eylem'in dolduracağı `keyboard_read_event` sözleşmesi (`struct key_event`, `KEY_*`, `KEYMOD_*`) |
| `kernel/input/keyboard.c` | değişti | 128 baytlık halka tampon; test döngüsü artık kuyruktan okuyor |
| `kernel/include/timer.h` | **yeni** | Tik sayacının arayüzü |
| `kernel/core/timer.c` | **yeni** | Tik sayacı. Zamanlayıcı kurulana kadar `timer_hz() == 0` |
| `kernel/include/arch.h` | değişti | `arch_interrupts_init`, `arch_wait_for_interrupt`, `arch_reboot` |
| `arch/x86_64/cpu/cpu.c` | değişti | `arch_interrupts_init` (şimdilik boş, E1-E7 dolduracak), `arch_wait_for_interrupt` |
| `arch/x86_64/drivers/ps2kbd.c` | değişti | `arch_reboot` (8042 reset hattı, yedek: üçlü hata) |
| `kernel/core/main.c` | değişti | selftest'ten sonra `arch_interrupts_init()` çağrılıyor |
| `kernel/core/selftest.c` | değişti | Kuyruk için 7 yeni test (85 → 92) |

---

## 2. Neden bir kuyruk?

```
 şimdi:   ana döngü ──keyboard_poll()──► arch_kbd_poll ─┐
                                                         ▼
                                           keyboard_push_scancode ──► [kuyruk] ──► okuyan
                                                         ▲
 E7'den sonra:   IRQ1 kesmesi ───────────────────────────┘
```

Kesme, ana döngü ne yapıyor olursa olsun araya girer. Kesmenin içinde uzun iş
(ekrana yazmak, tuşu çözmek) yapılmaz; bayt kuyruğa bırakılır ve kesme hemen
biter. Çözme işi ana döngüde, sırası gelince yapılır.

**Halka tampon:** `head` sıradaki yazılacak yeri, `tail` sıradaki okunacak yeri
gösterir. İkisi eşitse kuyruk boştur. Sonuna gelince başa sarar. Yalnızca kesme
`head`'i, yalnızca ana döngü `tail`'i değiştirdiği için kilit gerekmez.

Kuyruk doluysa yeni bayt atılır ve `keyboard_dropped()` artar. 128 bayt, insan
hızında yazarken asla dolmaz; dolarsa ana döngü bir yerde takılmış demektir.

## 3. `arch_wait_for_interrupt` neden hlt'yi kendi seçiyor?

`hlt` işlemciyi bir sonraki kesmeye kadar uyutur. Kesmeler kapalıyken (şu an
öyle) `hlt` hiç uyanmaz ve sistem donar. Fonksiyon RFLAGS'taki IF bitine bakar:
açıksa `hlt`, kapalıysa kısa bir `pause`. Böylece döngüler bugün de, E7'den
sonra da aynı kodla çalışır.

## 4. Kimin neyi dolduracağı

| Fonksiyon | Şu an | Kim, hangi görevde |
|---|---|---|
| `arch_interrupts_init` | boş | Efe, E1-E7 |
| `timer_set_hz`, `timer_tick` | çağıran yok | Efe, E5 (PIT kesmesi) |
| `keyboard_push_scancode` çağrısı | `keyboard_poll` içinde | Efe, E7 (IRQ1'e taşır) |
| `keyboard_read_event` | yalnızca bildirim | Eylem, Y1-Y3 |

## 5. Nasıl test edilir?

```sh
make && make test     # "selftest: 92/92 basarili" ve BAŞARILI
make run              # tuş kodları adım 1'deki gibi gelmeli
```
