# Aşama 5 Planı: Kesmelerle çalışan girdi sistemi ve komut satırı

**Tarih:** 02.12.2026
**Kimler için:** Efe (kesme altyapısı) ve Eylem (klavye ve komut satırı)
**Hocanın isteği (06.11.2026 görüşmesi):** İmlecin yanıp söndüğü, komut yazılabilen bir girdi sistemi.

---

## 1. Dönem sonunda hocaya göstereceğimiz şey

Sistem açılır, test ve bilgi satırları geçer, sonra şuna benzer bir ekran gelir (sayılar örnek):

```
UEFI OS komut satırı. Komutları görmek için: help
> mem
Usable           :    213 MiB
Boot reclaimable :     29 MiB
> uptime
Açık kalma süresi: 00:01:37 (9712 tik, 100 Hz)
> echo Pijamalı hasta yağız şoföre çabucak güvendi
Pijamalı hasta yağız şoföre çabucak güvendi
> crash pf
╔══════════════ İŞLEMCİ İSTİSNASI ══════════════╗
  #PF  Page Fault (sayfa hatası)   vektör 14
  Hata kodu: 0x0002 (yazma, sayfa yok)
  CR2 (erişilen adres): 0x00007fff00000000
  RIP 0x000000000010273a  RSP 0x0000000000117f58
  RAX ...  RBX ...  (tüm register'lar)
╚════════════════════════════════════════════════╝
Sistem durduruldu.
> _                                    ← imleç yanıp sönüyor
```

Bunun hocaya anlatılabilecek dört güçlü yanı var:

1. **İşlemci artık bizim kurallarımızla çalışıyor.** Kendi GDT ve IDT'miz kurulu. Firmware'in tablolarına hiç güvenmiyoruz.
2. **Hata olduğunda sistem ne olduğunu söylüyor.** Bir sıfıra bölme ya da geçersiz adres erişimi "sessiz donma" yerine hangi komutta, hangi adreste, hangi register değerleriyle olduğunu gösteren bir ekrana dönüşüyor. Bu ekran GDB ile birlikte (İP5) hata ayıklamanın da temeli.
3. **İşlemci boşta beklerken uyuyor.** Yoklama döngüsü (%100 CPU) kalkıyor, yerine `hlt` geliyor. Tuşa basılınca ya da zamanlayıcı tiklediğinde işlemciyi kesme uyandırıyor.
4. **Türkçe klavye ve komut satırı.** ğ, ü, ş, ı, İ, ö, ç doğrudan yazılabiliyor. Silme tuşu Türkçe harfin iki baytını birlikte siliyor.

---

## 2. Neden iki ayrı iş hattı, nasıl çakışmayacağız?

İş doğal olarak ikiye ayrılıyor:

| | Efe | Eylem |
|---|---|---|
| Klasör | `arch/x86_64/cpu/`, `arch/x86_64/drivers/`, `kernel/core/` | `kernel/input/`, `kernel/shell/` (yeni) |
| Konu | İşlemci, kesmeler, donanım zamanlayıcısı | Tuş kodunu karaktere, karakteri komuta çevirmek |
| Donanıma dokunuyor mu? | Evet (`arch/` katmanı) | Hayır (ortak kod) |

İki taraf yalnızca **ilk gün birlikte yazacağımız küçük bir arayüz** üzerinden konuşuyor. Arayüz sabit kaldığı sürece ikiniz aynı dosyaya dokunmadan paralel çalışabilirsiniz.

### 2.1 Ortak arayüz (ilk PR, ayrıntı: [ADIM2_ORTAK_ARAYUZ.md](ADIM2_ORTAK_ARAYUZ.md))

```c
/* kernel/include/keyboard.h  — Eylem'in katmanı */
bool keyboard_init(void);
void keyboard_push_scancode(uint8_t sc);       /* Ham baytı kuyruğa koy. IRQ1'den çağrılabilir. */
bool keyboard_pop_scancode(uint8_t *sc);       /* Kuyruktan ham bayt al */
void keyboard_poll(void);                      /* Kesmeler gelene kadar: yoklama → kuyruk */
bool keyboard_read_event(struct key_event *ev);/* Y1-Y3: çözülmüş tuş (KEY_CHAR + UTF-8, KEY_ENTER, ok tuşları...) */

/* kernel/include/timer.h  — Efe'nin katmanı */
void     timer_set_hz(uint32_t hz);            /* PIT kurulunca */
void     timer_tick(void);                     /* Her IRQ0'da */
uint64_t timer_ticks(void);
uint32_t timer_hz(void);                       /* Zamanlayıcı yoksa 0 */
uint64_t timer_uptime_ms(void);
void     timer_sleep_ms(uint32_t ms);

/* kernel/include/arch.h  — Efe'nin katmanı */
void arch_interrupts_init(void);               /* GDT, IDT, PIC, PIT kur; sti */
void arch_wait_for_interrupt(void);            /* Kesmeler açıksa hlt, değilse pause */
_Noreturn void arch_reboot(void);              /* 8042 üzerinden yeniden başlat */
```

**Geçiş planı (kimse kimseyi beklemesin diye):**

- Efe'nin kesmeleri hazır olana kadar ana döngü `keyboard_poll()` çağırır; o da
  denetleyicideki baytları `keyboard_push_scancode` ile kuyruğa koyar.
- Efe IRQ1'i bağlayınca aynı `keyboard_push_scancode` çağrısı kesme fonksiyonunun içine taşınır. Eylem'in kodunda tek satır değişmez.
- `timer_ticks()` hazır olana kadar `uptime` komutu "zamanlayıcı yok" yazar.

---

## 3. Efe'nin görevleri: Kesme altyapısı

Önerilen dosyalar: `arch/x86_64/cpu/gdt.c`, `cpu/idt.c`, `cpu/isr.asm`, `drivers/pic.c`, `drivers/pit.c`, `kernel/core/timer.c`, `kernel/core/exception.c`.

| # | Görev | Bitti sayılması için |
|---|---|---|
| E1 | **Kendi GDT'miz + TSS.** Kod/veri segmentlerini yeniden yükle (`lgdt`, `ltr`, CS için uzak dönüş). TSS'te çift hata (#DF) için ayrı bir yığın (IST1). | `selftest`: GDT yüklendikten sonra CS/SS doğru seçicileri gösteriyor. |
| E2 | **IDT + 32 işlemci istisnası.** `isr.asm`'de her vektör için kısa bir giriş kodu, ortak bir kaydetme/geri yükleme kodu, C'de tek bir dağıtıcı. | `int3` komutu çalıştırılıp **geri dönülebiliyor** (selftest'e eklenir). |
| E3 | **İstisna ekranı.** İstisnanın adı, hata kodu, `CR2` (sayfa hatasında), tüm register'lar. Seri porta da aynısı. | `crash div0`, `crash ud`, `crash pf` her biri doğru ekranı veriyor. |
| E4 | **PIC (8259) yeniden ayarı.** IRQ0-15'i 32-47'ye taşı, hepsini maskele, `irq_register(n, fonk)` ve EOI. | Sahte (spurious) IRQ7/15 doğru yok sayılıyor. |
| E5 | **PIT zamanlayıcı, 100 Hz.** `timer_ticks`, `timer_sleep_ms`, `uptime`. | `timer_sleep_ms(1000)` QEMU'da yaklaşık 1 saniye. |
| E6 | **Yanıp sönen imleç.** `fbcon`'a imleç çizme/silme; zamanlayıcı her 50 tikte (0,5 s) durumunu değiştirir. | İmleç yazı yazılırken kaybolmuyor, kaydırmada iz bırakmıyor. |
| E7 | **Klavyeyi IRQ1'e bağlamak, `sti` + `hlt`.** `ps2kbd.c`'de IRQ1 açılır; kesme fonksiyonu baytı `keyboard_push_scancode`'a verir. | Ana döngüde yoklama kalmadı. Boşta işlemci uyuyor. |

**Dikkat edilecek tuzaklar** (bunları hocaya anlatırken de kullanabilirsin):

- Bazı istisnalar yığına **hata kodu koyar**, bazıları koymaz (8, 10-14, 17, 21, 29, 30 koyar). Giriş kodları yığını eşitlemek için koymayanlara sahte bir 0 itmeli. Yoksa geri dönüşte yanlış adrese atlanır.
- Kesme fonksiyonu C'ye geçmeden önce yığın 16 bayt hizalı olmalı (ABI kuralı).
- Firmware'in GDT'si "Boot reclaimable" bellekte. Kendi GDT'miz yüklenmeden o bölge kullanılmamalı (`Sistem_Yapısı.md`).
- EOI unutulursa PIC o hattan bir daha kesme göndermez. Klavye "bir tuştan sonra donar".

---

## 4. Eylem'in görevleri: Türkçe klavye ve komut satırı

Önerilen dosyalar: `kernel/input/keyboard.c`, `kernel/input/keymap_tr.c`, `kernel/shell/line.c`, `kernel/shell/shell.c`, `kernel/shell/commands.c`.

| # | Görev | Bitti sayılması için |
|---|---|---|
| Y1 | **Tuş kuyruğu ve durum makinesi.** `keyboard_push_scancode` bir halka tampona (ring buffer) yazar. Okuyan taraf `e0` önekini, basma/bırakmayı ve Shift, Ctrl, Alt, AltGr, Caps Lock durumunu çözer. | Shift basılı tutulup bırakıldığında durum doğru. Caps Lock açıkken Shift küçük harf verir. |
| Y2 | **Türkçe Q tabloları.** `normal[128]`, `shift[128]`, `altgr[128]`. Elemanlar UTF-8 metin (`const char *`). | Tüm harf ve rakam tuşları ve AltGr ile `@ # $ { [ ] } \ \| € <`. Tabloyu adım 1 çıktısıyla doğrula (`ADIM1_KLAVYE.md`). |
| Y3 | **Türkçe büyük/küçük harf.** Caps Lock'ta `i → İ` ve `ı → I`. | `İstanbul` ve `ISPARTA` doğru yazılıyor. |
| Y4 | **Satır düzenleyici.** Enter, Backspace (UTF-8'e duyarlı: `ş` iki bayt birlikte silinir), sol/sağ ok ile satır içinde gezinme, yukarı/aşağı ok ile **komut geçmişi** (son 16 komut). | `ğğğ` yazıp üç kez silince satır boş kalıyor, ekranda iz kalmıyor. |
| Y5 | **Komut satırı.** Satırı kelimelere böl (`argc/argv`), komut tablosundan bul, çağır. Bilinmeyen komutta öneri: "Komut bulunamadı. help yazın." | Yeni komut eklemek = tabloya bir satır. |
| Y6 | **Komutlar.** `help`, `clear`, `echo`, `mem` (boot_info'dan bellek özeti), `uptime`, `reboot`, `color <renk>`, `crash <div0\|ud\|pf>` (Efe'nin istisna ekranını gösterir), `about`. | Her komutun `help` satırı var. |
| Y7 | **Otomatik klavye testi.** `run.sh --test`'e QEMU monitörünün `sendkey` komutuyla tuş gönderme eklenir (ör. `echo merhaba` + Enter). Test, seri logda `merhaba` çıktısını arar. | `make test` klavye ve komut satırını da sınıyor. |

**Dikkat edilecek tuzaklar:**

- Türkçe `i` tuşu (kod `28`), ABD klavyesinde `'` tuşudur. `ı` ise ABD'nin `i` tuşudur (kod `17`). Tabloyu yazarken ezberden değil, test çıktısından yürü.
- Ekranda silme: `\b` imleci bir geri alır ama harfi silmez. `"\b \b"` gönder.
- Kesme fonksiyonu (Efe'nin tarafı) uzun iş yapmamalı. `keyboard_push_scancode` yalnızca kuyruğa yazsın, çözümleme ana döngüde olsun.

---

## 5. Zaman çizelgesi

| Hafta | Efe | Eylem | Ortak |
|---|---|---|---|
| **1** (2-9 Ara) | E1 GDT/TSS, E2 IDT + `int3` testi | Y1 kuyruk ve durum makinesi, Y2 Türkçe Q | GitHub deposu, ortak arayüz PR'ı (bölüm 2.1) |
| **2** (9-16 Ara) | E3 istisna ekranı, E4 PIC | Y3 büyük/küçük harf, Y4 satır düzenleyici | Hocaya ara gösterim: istisna ekranı + Türkçe yazı |
| **3** (16-23 Ara) | E5 PIT, E6 imleç, E7 IRQ1 + `hlt` | Y5-Y6 komut satırı ve komutlar | Birleştirme: yoklama kalkar |
| **4** (23-30 Ara) | İP4b: USB bellekle gerçek bilgisayarda açılış | Y7 otomatik klavye testi | İP5: GDB ile canlı hata ayıklama gösterimi |
| **Ocak** | Final raporu (bölüm 4 sonuçları) | Final raporu (girdi sistemi bölümü) | Sunum, EK-4 kayıtları |

**İsteğe bağlı (zaman kalırsa, hocanın 06.11 önerisi):** Önyükleyicide font ve çözünürlük seçme menüsü. Bellenim servisleri açıkken GOP'tan desteklenen çözünürlükler listelenir, seçilen mod ayarlanır ve `boot_info`'ya yazılır. Önce kim biterse o alır.

---

## 6. Kod dışında yapılacaklar

- **EK-4 Süreç Takip Formu, 4. satır:** Klavye adımını hocaya gösterdiğimiz görüşme henüz forma yazılmadı. "Risk / önlem" sütunu boş kalırsa ST4 puanı etkilenir.
- **Her görev için kısa not:** `docs/ADIM2_...md` biçiminde. Adım 1 notundaki gibi "ne değişti, neden, nasıl test edilir, hocaya nasıl anlatılır" başlıkları. Final raporunun 4. bölümü bu notlardan çıkacak.
- **Kod yorumları:** Hocanın isteği. Kendi yazdığınız dosyada her fonksiyonun üstünde "ne yapar, neden gerekli" yorumu olsun.
- **Her PR'dan önce `make test`.** Bölüm 7'deki kurallar.

---

## 7. Birlikte çalışma kuralları

1. `main` dalına doğrudan yazılmaz. Her görev kendi dalında (`efe/idt`, `eylem/turkce-q`), PR ile girer.
2. PR'ı diğer kişi inceler. "Okudum, anladım" demek de inceleme sayılır. Hoca "herkes kodu anlasın" dediği için bu önemli.
3. `make test` geçmeyen PR birleştirilmez.
4. Ortak arayüz dosyaları (`arch.h`, `keyboard.h`, `timer.h`) değişecekse önce diğer kişiye haber verilir.

Ayrıntılı Git adımları: [GITHUB.md](GITHUB.md).
