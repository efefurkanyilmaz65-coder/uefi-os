# Girdi Sistemi, Adım 1: Klavyeden tuş kodu okumak

**Tarih:** 25.11.2026
**Kimler için:** Efe ve Eylem
**Hedef:** Klavyede bir tuşa basınca o tuşun kodunu ekranda görmek.

> **02.12.2026 notu:** Dosyalar klasörlere taşındı. Bu belgedeki yollar şimdi şöyle:
> `arch/x86_64/drivers/ps2kbd.c`, `kernel/input/keyboard.c`, `kernel/core/main.c`.

---

## 1. Ne değişti?

| Dosya | Durum | Ne yapıyor |
|---|---|---|
| `arch/x86_64/ps2kbd.c` | **yeni** | PS/2 klavye denetleyicisiyle konuşan kod. Portlara (0x60, 0x64) burada dokunuluyor. |
| `kernel/keyboard.c` | **yeni** | Gelen tuş kodlarını ekrana basan test döngüsü. |
| `kernel/include/keyboard.h` | **yeni** | `keyboard.c`'nin başlığı. |
| `kernel/include/arch.h` | değişti | `arch_kbd_init` ve `arch_kbd_poll` fonksiyonlarının bildirimleri eklendi. |
| `kernel/main.c` | değişti | Sondaki `arch_halt()` yerine `keyboard_scancode_test()` çağrılıyor. `#include "keyboard.h"` eklendi. |

Makefile değişmedi. Yeni `.c` dosyaları kendiliğinden derleniyor.

### Neden iki ayrı dosya?

Celal'in kurduğu düzende `kernel/` klasöründeki ortak kod donanıma doğrudan dokunmuyor. Donanıma sadece `arch.h` içindeki fonksiyonlar üzerinden erişiyor. Port okuma ve yazma (`inb` ve `outb`) yalnızca x86'ya ait, bu yüzden `arch/x86_64/` altında duruyor. Biz de aynı kuralı izledik:

- **`ps2kbd.c` (x86'ya özel):** Donanımdan ham bir bayt alır, hepsi bu.
- **`keyboard.c` (ortak):** O baytla ne yapılacağına karar verir. Şimdilik ekrana basıyor. Türkçe Q tablosu da ileride buraya gelecek.

---

## 2. Klavye bilgisayara nasıl bağlı?

Klavye ile işlemci arasında **8042 PS/2 denetleyicisi** adında küçük bir çip var. İşlemci bu çiple iki port üzerinden konuşuyor:

- **0x60 veri portu:** Tuş kodu buradan okunur.
- **0x64 durum/komut portu:**
  - Okunursa durum baytı gelir.
  - Yazılırsa denetleyiciye komut gider.

Durum baytının bizi ilgilendiren üç biti var:

| Bit | Adı | Anlamı |
|---|---|---|
| 0 | OBF | 1 ise okunmayı bekleyen bir bayt var |
| 1 | IBF | 1 ise denetleyici meşgul; yazma, bekle |
| 5 | AUX | 1 ise bekleyen bayt fareden geldi |

Gerçek bilgisayarların çoğunda fiziksel PS/2 girişi yok. Ama QEMU, PS/2 klavye taklit ediyor. Gerçek makinede ne olacağını 6. bölümde anlattık.

---

## 3. Yoklama (polling) nedir, neden kesme kullanmıyoruz?

Normalde klavye, tuşa basılınca işlemciye bir **kesme** (IRQ1) gönderir. Ama kesmeleri karşılayacak tablo (IDT) henüz yok ve `entry.asm` kesmeleri `cli` ile kapatmış durumda. Bu yüzden şimdilik sürekli soruyoruz: "Yeni bayt var mı?"

```c
for (;;) {
    if (!arch_kbd_poll(&sc)) continue;   // yoksa tekrar sor
    ...                                  // varsa işle
}
```

Bu yöntem çalışır, ama işlemciyi %100 meşgul eder. Efe'nin IDT işi bitince klavyeyi IRQ1 kesmesine bağlayacağız. İşlemci de tuş gelene kadar `hlt` ile uyuyacak.

---

## 4. `ps2kbd.c` satır satır

### `arch_kbd_init()`: denetleyiciyi hazırlamak

Firmware (OVMF) klavyeyi bir şekilde ayarlamış olabilir, ama ona güvenmiyoruz. Celal seri port için de aynısını yapmıştı.

1. **`flush()`:** Firmware'den kalmış, okunmamış baytları okuyup atıyoruz.
2. **Yapılandırma baytını okumak:** 0x64'e `0x20` komutunu yazıyoruz. Cevap 0x60'tan geliyor.
3. **Baytı değiştirip geri yazmak:**
   - **bit 6 (çeviri) = 1:** Klavye hangi kod setini kullanırsa kullansın, bize her zaman **set 1** kodları gelsin.
   - **bit 4 = 0:** Klavye saati açık olsun, yoksa klavye susar.
   - **bit 0 = 0:** IRQ1 kapalı olsun, çünkü şimdilik yoklama yapıyoruz.

   Geri yazmak için 0x64'e `0x60` komutunu, ardından 0x60'a yeni baytı yazıyoruz.
4. **`0xAE`:** Klavye portunu açıyoruz.
5. **`0xF4`:** Klavyeye "tuş göndermeye başla" diyoruz. Klavye `0xFA` (ACK) ile cevap veriyor. Bu cevabı okuyup atıyoruz ki tuş kodu sanılmasın.

Her yazmadan önce `wait_can_write()` ile IBF'nin 0 olmasını, her okumadan önce `wait_can_read()` ile OBF'nin 1 olmasını bekliyoruz. Bu iki fonksiyon en fazla 100.000 kez deniyor. Denetleyici bozuksa sistem sonsuza kadar takılmasın diye bu sınırı koyduk.

### `arch_kbd_poll()`: bir bayt var mı?

```c
uint8_t status = inb(0x64);
if (!(status & 0x01)) return false;   // OBF = 0: bayt yok
uint8_t data = inb(0x60);             // baytı oku (okumak tamponu boşaltır)
if (status & 0x20) return false;      // fareden geldiyse yok say
*scancode = data;
return true;
```

Bu fonksiyon hiç beklemiyor. Bayt varsa veriyor, yoksa hemen `false` dönüyor.

---

## 5. Tuş kodları (scancode set 1)

- **Basma ve bırakma:** Tuşa basınca bir kod gelir (*make*). Bırakınca aynı kodun 7. biti 1 yapılmış hâli gelir (*break* = make + 0x80). Örnek: A tuşu basınca `1e`, bırakınca `9e`.
- **Basılı tutma:** Tuş basılı tutulursa make kodu tekrar tekrar gelir.
- **Genişletilmiş tuşlar:** Bazı tuşlar önce `e0` gönderir. Örnekler:
  - oklar: `e0 48` / `e0 50` / `e0 4b` / `e0 4d`
  - sağ Ctrl: `e0 1d`
  - AltGr: `e0 38`

  `keyboard.c` bu ön eki görünce aklında tutuyor ve bir sonraki kodun başına "e0" yazıyor.

### Türkçe Q için başvuru tablosu (Eylem'in sonraki adımı)

Kodlar tuşun klavyedeki **yerine** göre gelir, üzerinde yazan harfe göre değil. Türkçe Q'yu ABD klavyesinden ayıran tuşlar şunlar:

| Kod | ABD'de | Türkçe Q (normal / Shift) |
|---|---|---|
| `17` | i | **ı / I** |
| `1a` | [ | **ğ / Ğ** |
| `1b` | ] | **ü / Ü** |
| `27` | ; | **ş / Ş** |
| `28` | ' | **i / İ** |
| `2b` | \ | **, / ;** |
| `33` | , | **ö / Ö** |
| `34` | . | **ç / Ç** |
| `35` | / | **. / :** |

Diğer önemli kodlar:

| Grup | Kodlar |
|---|---|
| Rakamlar `1`–`0` | `02`–`0b` |
| Satır harfleri | `10`=q … `19`=p · `1e`=a … `26`=l · `2c`=z … `32`=m |
| Özel tuşlar | Enter `1c`, Backspace `0e`, Boşluk `39`, Tab `0f` |
| Değiştirici tuşlar | Sol Shift `2a`, sağ Shift `36`, Caps Lock `3a`, sol Ctrl `1d`, sol Alt `38` |

> **Önemli:** Bu tabloyu bugünkü testin çıktısıyla kendiniz doğrulayın. Bugünkü programın amacı da bu: bir tuşa basın, ekranda çıkan kodu tabloyla karşılaştırın. Tablodaki bilgiler standart set 1 değerleri; yine de gerçek çıktıya bakmadan Türkçe tabloyu yazmayın.

---

## 6. Nasıl test edilir?

```bash
cd ~/uefi-os
make            # derle
make run        # QEMU penceresi açılır
```

1. QEMU penceresinde ekran açılır ve "Kernel: Asama 4 tamamlandi" yazısı görünür. Altında şu mesaj olur: *"Klavye testi: QEMU penceresine tiklayip tuslara basin."*
2. **Pencerenin içine tıklayın**, yoksa tuşlar QEMU'ya değil Windows'a gider.
3. A tuşuna basıp bırakın. Ekranda şunu görmelisiniz:
   ```
   basildi  : 1e
   birakildi: 9e  (tus 1e)
   ```
4. Aynı satırlar terminale de düşer, çünkü `kprintf` seri porta da yazıyor.
5. Ok tuşlarını, Shift'i, AltGr'yi ve Türkçe harfleri (ğ, ü, ş, i, ö, ç, ı) tek tek deneyip kodlarını not alın.

`make test` hâlâ çalışmalı. Test, "Asama 4 tamamlandi" satırını gördüğü an QEMU'yu kapatıyor. Klavye döngüsü bu satırdan sonra başladığı için teste engel olmuyor.

### Bir şey ters giderse

| Belirti | Olası sebep |
|---|---|
| Ekranda "Klavye denetleyicisi cevap vermedi" yazıyor | Denetleyiciye ulaşılamadı. Bu metni ve seri port çıktısını Claude'a gönderin. |
| Mesaj çıkıyor ama tuşlara basınca hiçbir şey olmuyor | QEMU penceresine tıklamamışsınızdır. Yine olmazsa `run.sh` içinde QEMU'ya `-device usb-kbd` eklenmiş mi bakın; eklenmişse PS/2 yerine USB klavye kullanılıyordur. |
| Her tuşa basınca anlamsız iki-üç kod geliyor | Çeviri biti açılmamış olabilir, set 2 kodları geliyordur. |

**Gerçek bilgisayarda:** Çoğu dizüstünde dahili klavye içeride hâlâ PS/2 olarak bağlıdır, yani büyük ihtimalle çalışır. USB klavyede ise BIOS/UEFI ayarlarındaki "USB Legacy Support" seçeneği açık değilse hiçbir şey gelmeyebilir. Bunu USB testi sırasında ayrıca deneyeceğiz.

---

## 7. Sıradaki adımlar

**Eylem:**
1. Kodları tabloyla doğrulayıp `keyboard.c` içine Türkçe Q tablolarını yazmak. İki dizi olacak:
   - `normal[128]`
   - `shift[128]`

   Türkçe harfler UTF-8 olarak saklanacak, yani her eleman bir `const char *` olacak.
2. Shift ve Caps Lock durumunu takip etmek. Basma ve bırakma kodları sayesinde Shift'in o an basılı olup olmadığı bilinebilir.
3. Satır tamponu yazmak: Enter satırı bitirir, Backspace son karakteri siler. Türkçe harfler 2 bayt olduğu için ikisi birlikte silinmeli.
4. Komut satırı: `help`, `clear`, `echo`, `mem`, `reboot`.

**Efe:**
1. Kendi GDT'mizi kurmak.
2. IDT'yi kurup işlemci istisnalarını (0–31) yakalamak.
3. PIC'i yeniden ayarlamak (IRQ'ları 32–47 aralığına taşımak).
4. Zamanlayıcıyı (PIT) ve yanıp sönen imleci yazmak.

IDT bitince yoklama döngüsü kaldırılacak. Klavye IRQ1 kesmesiyle çalışacak.

---

## 8. Hocaya anlatırken

- **"Klavyeden nasıl okuyorsunuz?"** PS/2 denetleyicisinin durum portuna bakıyoruz. Okunacak bayt varsa veri portundan okuyoruz. Kesmeler henüz kapalı olduğu için yoklama kullanıyoruz.
- **"Neden 0x60 ve 0x64?"** Bunlar 8042 denetleyicisinin sabit I/O port adresleri. x86'da bazı cihazlara bellek adresiyle değil, ayrı bir I/O port alanından `in`/`out` komutlarıyla erişiliyor.
- **"Tuşu bıraktığını nereden anlıyorsunuz?"** Bırakma kodunun 7. biti 1 oluyor, yani basma kodu + 0x80.
- **"Neden kodu iki dosyaya böldünüz?"** Donanıma özel kısım `arch/` altında, ortak mantık `kernel/` altında duruyor. Başka bir mimariye geçersek sadece `arch` kısmını yeniden yazmamız yetiyor.
