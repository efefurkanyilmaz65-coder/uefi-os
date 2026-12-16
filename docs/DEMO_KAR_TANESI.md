# Grafik gösterimi: Dönen 3D kar tanesi

**Tarih:** 12.12.2026
**Çalıştırmak için:** komut satırında `kar` yazın (ya da `make run DEMO=kar` ile açılışta doğrudan açın)
**Tuşlar:** oklar döndürür, `+` / `-` yakınlaştırır, boşluk dönmeyi durdurur, Esc konsola döner.

Ekran kartı sürücüsü yok, OpenGL yok, işletim sistemi yok; ekranda dönen bir kar tanesi var.
Her pikseli işlemci hesaplıyor. Hocanın 3D şekil önerisinin ilk hâli ve 06.11'de konuştuğumuz
"framebuffer'a yazarken bütün işi CPU yapıyor" konusunun canlı gösterimi.

---

## 1. Ne değişti?

| Dosya | Durum | Ne yapıyor |
|---|---|---|
| `kernel/demo/snowflake.c` | **yeni** | Kar tanesi modeli, 3D döndürme, perspektif, çizgi çizme, yağan kar, yazılar |
| `kernel/demo/sin_table.h` | **yeni** | Önceden hesaplanmış sinüs tablosu (float yerine) |
| `kernel/include/demo.h` | **yeni** | `snowflake_demo()` |
| `arch/x86_64/cpu/tsc.c` | **yeni** | `arch_cycles()` (rdtsc) ve saniyedeki adım sayısının ölçümü |
| `kernel/include/arch.h` | değişti | `arch_cycles`, `arch_cycles_per_second` |
| `kernel/video/fb.c`, `fb.h` | değişti | `fb_present()`: RAM'deki kareyi ekrana tek seferde kopyalar |
| `kernel/console/fbcon.c`, `fbcon.h` | değişti | `fbcon_redraw()`: demodan çıkınca yazı konsolunu geri çizer |
| `kernel/core/main.c` | değişti | `DEMO=kar` ile derlendiyse klavye testinden önce demoyu açar |
| `Makefile` | değişti | `DEMO=kar` seçeneği; **ayrıca bir hata düzeltmesi** (bkz. bölüm 5) |

Eylem'in klavye kodu ve Efe'nin kesme kodu değişmedi. Demo sadece onları kullanıyor.

---

## 2. Bir kare nasıl çiziliyor?

1. **Arka plan:** RAM'deki tampona (1280x800, yaklaşık 4 MiB) satır satır gece mavisi geçiş.
2. **Yağan kar:** 260 nokta. Her biri 3D konumlu. Yakındakiler hızlı düşer, büyük ve parlak görünür;
   uzaktakiler yavaş, küçük ve soluk. Derinlik hissi bu farktan (paralaks) geliyor.
3. **Kar tanesi:** 276 çizgilik bir model, iki uç noktası 3D. Her uç nokta:
   - Z, X ve Y eksenleri etrafında döndürülür (3 döndürme, 12 çarpma),
   - perspektifle 2D'ye izdüşürülür: `ekran_x = x * odak / (z + uzaklık)`. Uzaktaki şey küçük görünür,
   - Bresenham algoritmasıyla çizilir (yalnızca tam sayı toplama ve karşılaştırma).
   Yakındaki çizgiler parlak, uzaktakiler soluk çizilir. Üst üste binen pikselde "parlak olan kazanır",
   bu yüzden kesişimler ışıldar.
4. **Yazılar:** Konsol fontuyla tamponun üstüne (FPS dahil).
5. **Ekrana kopyalama:** Tampon tek seferde framebuffer'a kopyalanır. Doğrudan ekrana çizseydik
   yarım çizilmiş kareler görünür, ekran titrerdi (çift tampon tekniği).

### Kar tanesinin modeli

Gerçek kar kristalleri altıgen simetrilidir ve dallar ana kola 60 derecelik açıyla çıkar. Model de böyle:

- 6 ana kol, her kolun üç noktasından ±60 derece alt dallar, onların da alt dalları (iki kat dallanma, fraktal).
- Ortada altıgen bir prizma (üst ve alt altıgen, dikey kenarlar).
- Kollar merkezden uzaklaştıkça hafifçe öne ya da arkaya eğik. Gerçek kar tanesi düz bir levhadır;
  bu küçük eğim, döndürünce derinliğin görünmesini sağlıyor.

---

## 3. Float olmadan 3D matematik

Çekirdek `-mgeneral-regs-only` ile derleniyor: `float` ve `double` kullanılamıyor (kesmelerde FPU
register'larını kaydetmek zorunda kalmayalım diye). Bu yüzden:

- **Sabit noktalı sayı (Q14):** 1,0 yerine 16384 tutulur. `0,5 × 300` = `(8192 × 300) >> 14` = 150.
- **Sinüs tablosu:** `sin_table.h` içinde tam turu 1536 adıma bölen hazır tablo. 60 derece tam 256 adım,
  böylece kar tanesinin bütün açıları tablodaki bir değere denk geliyor. Kosinüs = çeyrek tur kaydırılmış sinüs.
- Çarpımlar taşmasın diye ara sonuçlar 32 bitte kalacak şekilde ölçeklendi (model birimi: kol uzunluğu 1000).

İlk 3D oyunlar (90'lar başı) da FPU'su olmayan işlemcilerde aynı yöntemle çalışıyordu.

---

## 4. Zamanlama: zamanlayıcı kesmesi olmadan

Efe'nin PIT zamanlayıcısı (E5) henüz yok. Animasyonun hızı makineden bağımsız olsun diye işlemcinin
**TSC** sayacını kullanıyoruz (`rdtsc`): işlemci açıldığından beri sabit hızla artan 64 bitlik sayaç.

TSC'nin saniyede kaç arttığını bilmek için açılışta bir kez ölçüyoruz: PIT'in **2. kanalını**
(hoparlör kanalı) 10 ms'lik tek atımlık sayıma kurup bitmesini yoklamayla bekliyoruz. Kesme yok,
E5'in kullanacağı 0. kanala dokunulmuyor. QEMU'da ölçülen değer yaklaşık 2700 MHz.

Her karede geçen süre ölçülüyor ve dönüş açısı süreyle orantılı artıyor: yavaş makinede kare sayısı
düşer ama kar tanesi yine 14 saniyede bir tur atar. Hızlı makinede saniyede 60 kareden fazla çizilmez.

---

## 5. Yan bulgu: Makefile'daki varsayılan hedef hatası

Depodaki Makefile'da `crash.src` damga kuralı `all`'dan önce tanımlandığı için **düz `make` komutu
hiçbir şey derlemiyordu**; varsayılan hedef `crash.src` olmuştu. `make run` ve `make test` kendi
bağımlılıklarıyla derlediği için fark edilmemişti. `.DEFAULT_GOAL := all` satırı eklendi.

---

## 6. Nasıl test edilir?

```bash
make run DEMO=kar
```

- Açılış yazıları geçer, birkaç saniye sonra kar tanesi açılır. Sol üstte FPS görünür.
- Oklarla döndür, `+` / `-` ile yaklaş, boşlukla durdur.
- Esc: konsol aynen geri gelir, ardından normal klavye testi başlar.
- `make test` etkilenmez (demo yalnızca `DEMO=kar` ile derlenir). QEMU'da (TCG) 60 FPS ölçüldü.

Bilinen sınırlar:
- Tampon kernel'in `.bss` bölümünde (4 MiB). Kernel artık 0x100000 - 0x527000 aralığını kaplıyor.
  QEMU'da bu bölge boş; gerçek bilgisayarda (İP4b) bu aralık doluysa önyükleyici kernel'i yükleyemez.
  Bellek yöneticisi geldiğinde tampon boş RAM'den ayrılacak.
- Çizgiler kenar yumuşatmasız (anti-aliasing yok).

---

## 7. Hocaya anlatırken

- **"Bunu GPU mu çiziyor?"** Hayır. GPU sürücümüz yok. Her pikseli işlemci hesaplayıp ekran belleğine yazıyor.
- **"3D'yi nasıl yapıyorsunuz?"** Her noktayı üç eksende döndürüp `x / z` ile perspektife çeviriyoruz,
  sonra iki nokta arasına Bresenham ile çizgi çekiyoruz.
- **"Float yokken sinüsü nereden buluyorsunuz?"** Önceden hesaplanmış tablodan; sayıları 16384 ile
  çarpılmış tam sayı olarak tutuyoruz (sabit noktalı aritmetik).
- **"Zamanlayıcınız yokken nasıl sabit hızda dönüyor?"** İşlemcinin TSC sayacıyla geçen süreyi ölçüyoruz;
  sayacın hızını açılışta PIT'in 2. kanalıyla 10 ms'de kalibre ediyoruz.

## 8. Sıradaki fikirler

- Efe'nin zamanlayıcısı (E5) gelince `arch_wait_for_interrupt` gerçekten uyuyacak (şu an `pause`).
- ~~Komut satırı (Y5) gelince `DEMO=kar` yerine `kar` komutu.~~ Yapıldı: `kar` komutu.
- Yüzeyleri boyamak ve ışıklandırmak; çok çekirdekle çizip FPS artışını göstermek.
