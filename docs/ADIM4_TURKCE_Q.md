# Aşama 5, Adım 4: Türkçe Q klavye düzeni

**Tarih:** 03.12.2026
**Kim:** Eylem (GitHub: #22, Y1-Y3 görevleri)
**Hedef:** Tuş kodlarını harfe çevirmek. Shift, Caps Lock ve AltGr ile birlikte
Türkçe Q klavyede yazılan her şeyin (ş ğ ü ö ç ı İ, € @ { } ...) ekranda doğru çıkması.

> **Not:** Bu belge yazılırken kod henüz derlenip QEMU'da denenmedi.
> 6. bölümdeki testi ilk yapan kişi sonucu buraya eklesin.

---

## 1. Ne değişti?

| Dosya | Durum | Ne yapıyor |
|---|---|---|
| `kernel/input/keyboard.c` | değişti | Değiştirici tuşların takibi, üç Türkçe Q tablosu, `keyboard_read_event()`. Ekran testi artık ham kodları değil, çözülmüş metni yazıyor. |
| `kernel/include/keyboard.h` | değişti | Yalnızca bir yorum: `keyboard_read_event`'in artık uygulaması var. |
| `docs/ADIM4_TURKCE_Q.md` | **yeni** | Bu belge. |
| `README.md` | değişti | Belgeler tablosuna bu not eklendi. |

`main.c` ve Makefile değişmedi. `main.c` eskisi gibi `keyboard_scancode_test()` çağırıyor.
Bu fonksiyonun içi değiştiği için ekranda artık harfler görünüyor.

Değişiklik yalnızca `kernel/` altında, yani mimariden bağımsız kodda. Tablolar tuş kodu
(scancode set 1) ile çalışıyor. Baytı kimin getirdiğini (yoklama ya da ileride IRQ1) bilmiyor.

---

## 2. Nasıl çalışıyor: `keyboard_read_event()`

Ham baytlar Adım 2'deki kuyrukta bekliyor. `keyboard_read_event()` her çağrıldığında
kuyruktan bayt alıp şu 6 adımdan geçiriyor:

1. **`e0` ön eki mi?** Evet ise asıl kod bir sonraki baytta gelecek. `ext_pending = true`
   yapıp sıradaki bayta geçiyor.
2. **Baytı ikiye ayır.** 7. bit (`0x80`) tuşun bırakıldığını, kalan 7 bit (`sc & 0x7F`)
   hangi tuş olduğunu söylüyor.
3. **Değiştirici mi?** Shift, Ctrl, Alt, AltGr ve Caps Lock yalnızca iç durumu günceller.
   Bunlar için olay dönmez.
4. **Normal bir tuşun bırakılması mı?** Bu bizi ilgilendirmiyor, atlanır.
5. **Özel tuş mu?** Enter, Backspace, Tab, Esc, oklar, Home, End, Delete için
   `KEY_ENTER` gibi bir kod döner.
6. **Yazılabilir karakter mi?** Tablodan metin seçilir ve `KEY_CHAR` olarak döner.
   Tabloda karşılığı olmayan tuşlar sessizce atlanır. F1-F12, sayı bloğu rakamları
   ve tanımadığımız `e0`'lı tuşlar bunlara örnek.

Kuyruk boşalınca fonksiyon `false` döner ve beklemez. Yalnızca **basma** olayları dönüyor.
Tuş basılı tutulursa klavye aynı kodu tekrar tekrar gönderir, her biri ayrı bir olay olur.

Dönen olay `struct key_event`:

| Alan | İçerik |
|---|---|
| `code` | `KEY_CHAR`, `KEY_ENTER`, `KEY_UP` ... |
| `mods` | Basıldığı anda açık olan değiştiriciler (`KEYMOD_SHIFT`, `KEYMOD_CAPS` ...) |
| `text` | `KEY_CHAR` için UTF-8 metin, en fazla 4 bayt + `'\0'` |

---

## 3. Değiştirici tuşlar

| Tuş | Kod | Davranış |
|---|---|---|
| Sol Shift | `2a` | Basılıyken açık |
| Sağ Shift | `36` | Basılıyken açık |
| Sol Ctrl / sağ Ctrl | `1d` / `e0 1d` | Basılıyken açık |
| Alt | `38` | Basılıyken açık |
| AltGr | `e0 38` | Basılıyken açık |
| Caps Lock | `3a` | Her basışta açılıp kapanır |

**Sol ve sağ Shift neden ayrı tutuluyor?** Tek bir `shift` değişkeni olsaydı şu olurdu:
iki Shift'e birden bas, birini bırak. Bırakma kodu `shift = false` yapar, oysa diğer Shift
hâlâ basılı. Bu yüzden `lshift` ve `rshift` ayrı tutuluyor. "Shift basılı mı?" sorusunun
cevabı `lshift || rshift`. Ctrl için de aynısı geçerli (`lctrl`, `rctrl`).

**Sahte Shift (`e0 2a`):** Bazı klavyeler ok tuşları gibi genişletilmiş tuşlardan önce
`e0 2a` gönderir, bıraktıktan sonra da `e0 aa`. Bu gerçek bir Shift basışı değil.
`update_modifiers()` `e0`'lı `2a` ve `36`'yı değiştirici olarak "yakalayıp" hiçbir şey
değiştirmeden geçiyor. Böylece ok tuşuna basınca Shift basılı sanılmıyor.

**Caps Lock:** Basılı tutulan değil, aç/kapa bir tuş. Yalnızca basma kodunda
`caps = !caps` yapılıyor, bırakma koduna bakılmıyor.

Ctrl ve Alt şimdilik yalnızca `mods` içinde bildiriliyor, yazılan metni değiştirmiyorlar.
Ctrl+A için `text = "a"`, `mods` içinde `KEYMOD_CTRL` geliyor. Komut satırı ileride
bu bite bakabilir. Kod klavyeye LED komutu göndermediği için Caps Lock ışığı değişmez.

---

## 4. Türkçe Q tabloları

Üç tablo var: `tr_normal`, `tr_shift`, `tr_altgr`. Her biri 128 elemanlı ve indeks tuş kodu.
Kodlar tuşun klavyedeki **yerine** göre geliyor. ABD klavyesinde `;` yazan yerdeki tuş
(`27`) Türkçe Q'da `ş` yazıyor. Tablolar bu yerleri Türkçe harflere bağlıyor.

ABD klavyesinden farklı olan yerler:

| Kod | Normal | Shift |
|---|---|---|
| `17` | **ı** | **I** |
| `1a` | ğ | Ğ |
| `1b` | ü | Ü |
| `27` | ş | Ş |
| `28` | **i** | **İ** |
| `2b` | , | ; |
| `33` | ö | Ö |
| `34` | ç | Ç |
| `35` | . | : |
| `29` | " | é |
| `0c` | * | ? |
| `0d` | - | _ |
| `56` | < | > |

Rakam satırının Shift karşılıkları: `! ' ^ + % & / ( ) =`.

AltGr tablosu:

| Kod | `10` | `12` | `04` | `05` | `08` | `09` | `0a` | `0b` | `0c` | `0d` | `56` | `29` |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| AltGr | @ | € | # | $ | { | [ | ] | } | \ | \| | \| | < |

**`17 = ı`, `28 = i`:** Türkçe Q'da `i` harfi ABD klavyesindeki yerinde değil. ABD'de
`i` yazan tuş (`17`) bizde noktasız **ı**. Noktalı **i** ise ABD'de `'` yazan tuşta (`28`).

**Neden `const char *`, neden `char` değil?** Türkçe harfler UTF-8'de birden fazla bayt
tutuyor. `ş` = `C5 9F` (2 bayt), `€` = `E2 82 AC` (3 bayt). Bunlar tek bir `char`'a sığmaz.
Bu yüzden her eleman bir metin (`"ş"`). Karşılığı olmayan yerler `NULL` kalıyor,
yani "bu tuş bir şey yazmıyor". Ekran konsolu (`fbcon`) UTF-8'i zaten çözüyor,
metin olduğu gibi `kprintf("%s", ...)` ile yazılabiliyor.

**`[0x1E] = "a"` yazımı:** Buna C99 "designated initializer" deniyor. Dizinin `0x1E`'nci
elemanı `"a"` olsun demek. 128 elemanı sırayla saymaya gerek kalmıyor, yazılmayanlar `NULL` oluyor.

---

## 5. Caps Lock ve Türkçe büyük harf kuralı

`key_text()` metni şu sırayla seçiyor:

1. AltGr basılıysa `tr_altgr`. Shift ve Caps bu durumda etkisiz.
2. Değilse Shift basılı mı diye bakıyor (`upper`).
3. Caps Lock açıksa ve tuş **harf** ise `upper` tersine dönüyor.
4. `upper` ise `tr_shift`, değilse `tr_normal`.

| Caps | Shift | `28` tuşu | `17` tuşu | `02` tuşu |
|---|---|---|---|---|
| kapalı | yok | i | ı | 1 |
| kapalı | var | İ | I | ! |
| açık | yok | İ | I | 1 |
| açık | var | i | ı | ! |

**Caps neden yalnızca harfleri etkiliyor?** Gerçek klavyede de Caps Lock açıkken `1`'e
basınca `!` değil `1` çıkıyor. `is_letter_key()` harf tuşlarını üç aralıkla tanıyor:
`10`-`1b` (q … ü), `1e`-`28` (a … i), `2c`-`34` (z … ç).

**Türkçe kural (i → İ, ı → I) için ayrı kod yok.** İngilizcedeki gibi "küçük harften 32
çıkar" kuralı burada yanlış sonuç verir: `i`'nin büyüğü `I` olurdu. Biz büyük harfi
hesaplamıyoruz, `tr_shift` tablosundan okuyoruz. Tabloda `28` için `İ`, `17` için `I`
yazılı. Caps Lock da aynı tabloyu kullandığı için kural kendiliğinden doğru çalışıyor.

---

## 6. Nasıl test edilir?

```bash
cd ~/uefi-os
make            # derle
make run        # QEMU penceresi açılır
```

1. "Kernel: Asama 4 tamamlandi" satırının altında
   *"Klavye testi (Türkçe Q): QEMU penceresine tıklayıp yazın."* yazısı çıkar.
2. **Pencerenin içine tıklayın**, yoksa tuşlar QEMU'ya gitmez.
3. Türkçe Q klavyede şunları deneyin:

| Ne yapılacak | Beklenen |
|---|---|
| `ş ğ ü ö ç ı i` tuşları | `şğüöçıi` |
| Shift ile aynı tuşlar | `ŞĞÜÖÇIİ` |
| Caps Lock aç, `istanbul` yaz | `İSTANBUL` |
| Caps açıkken Shift + `istanbul` | `istanbul` |
| Caps açıkken rakamlar | `1234567890` (Caps rakamları etkilemez) |
| AltGr + Q, AltGr + E | `@`, `€` |
| Enter / Backspace / Tab | yeni satır / son karakteri siler / sekme |
| Oklar, Home, End, Delete, Esc | `[YUKARI]`, `[HOME]`, `[DEL]`, `[ESC]` gibi |

4. Aynı metin terminale de düşer, çünkü `kprintf` seri porta da yazıyor.

`make test` hâlâ çalışmalı. Test "Asama 4 tamamlandi" satırını görünce QEMU'yu kapatıyor,
klavye testi o satırdan sonra başlıyor.

### Bir şey ters giderse

| Belirti | Olası sebep |
|---|---|
| Harfler çıkıyor ama yanlış yerde | Tuş kodu ile tablo uyuşmuyor. O tuşun kodunu ADIM1_KLAVYE.md'deki tabloyla karşılaştırın; gerekirse ham kodları görmek için test döngüsünde `keyboard_read_event` yerine geçici olarak `keyboard_pop_scancode` ile kodu yazdırın. |
| Ok tuşuna basınca sonraki harf büyük çıkıyor | `e0 2a` sahte Shift'i gerçek sanılıyor. `update_modifiers()`'taki `ext` kontrolüne bakın. |
| Türkçe harf yerine `?` ya da kutu çıkıyor | Font o harfi içermiyor. Türkçe için Lat15-* veya Uni2-* fontu gerekiyor (Lat2-* olmaz). |

---

## 7. Sıradaki adımlar

- Tabloları Celal'in BIOS denemesindeki (project-os) `arch/x86_64/keyboard.c` tablolarıyla
  karşılaştırmak (#22'nin kalan maddesi).
- Y4-Y5: satır tamponu ve komut satırı. `keyboard_scancode_test()`'in yerine geçecek.
  Backspace, Türkçe harfin 2 baytını birlikte silmeli.
- Efe'nin IRQ1 işi bitince test döngüsündeki `keyboard_poll()` satırı kalkacak.
  `keyboard_read_event()` değişmeyecek.

---

## 8. Hocaya anlatırken

- **"Tuş kodunu harfe nasıl çeviriyorsunuz?"** Her tuş kodu bir dizinin indeksi. Shift,
  Caps Lock ve AltGr'nin durumuna göre üç tablodan birini seçip o indeksteki metni alıyoruz.
- **"Shift'e basıldığını nereden biliyorsunuz?"** Basma ve bırakma kodlarından. `2a` gelince
  sol Shift basılı, `aa` gelince bırakıldı. Durumu bir değişkende tutuyoruz.
- **"Neden sol ve sağ Shift ayrı?"** İkisine basıp birini bırakınca Shift hâlâ basılı
  sayılsın diye.
- **"`e0 2a` nedir?"** Bazı klavyelerin ok tuşlarıyla gönderdiği sahte Shift. `e0` ön ekiyle
  geldiği için gerçek Shift'ten ayırıp yok sayıyoruz.
- **"Türkçe `i`'nin büyüğünü nasıl buluyorsunuz?"** Hesaplamıyoruz, Shift tablosundan
  okuyoruz. Orada `İ` yazılı. Caps Lock da aynı tabloyu kullanıyor.
- **"Neden `char` değil `const char *`?"** `ş`, `ğ` gibi harfler UTF-8'de 2 bayt,
  `€` 3 bayt. Tek bir `char`'a sığmıyorlar.
- **"Caps Lock neden rakamları etkilemiyor?"** Gerçek klavyede de öyle. Kod önce tuşun
  harf olup olmadığına bakıyor.
- **"Kesmeler gelince bu kod değişecek mi?"** Hayır. Baytlar yine aynı kuyruğa gelecek,
  yalnızca kuyruğa onları koyan taraf değişecek.