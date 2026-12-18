# Böcek Avı: devre kartı arenasında küçük bir oyun

**Çalıştırmak için:** `make run`, sonra komut satırına `oyun` yazın. Başlık ekranında Enter ile
başlanır, Esc ile komut satırına dönülür.

Çekirdeği koruyan bir bekçiyi yönetiyorsunuz. Arena yeşil bir devre kartı; kartın dört kenarının
ortasındaki turuncu çerçeveli, içeri bakan oklu **G/Ç portlarından** içeri "bug"lar giriyor. Siyah **bellek çipleri**
engel: ne bekçi ne böcekler ne de mermiler içinden geçebiliyor. Her dalga 45 saniye sürüyor; süre
bitip arena temizlenince yeni bir kart düzenine geçiliyor. Üç dalga bitince "ÇEKİRDEK GÜVENDE!"

Sol panelde dalga, kalan süre, skor ve canlar; sağ panelde tuşlar (basılı olan tuş sarı yanar),
düşmanlar ve toplanacak eşyalar gösterilir.

Tür olarak yukarıdan bakışlı arena atıcısı (Stardew Valley'deki mini oyunlardan esinlenildi);
ad, karakterler, görseller ve kurgu bu projeye ait.

## 1. Tuşlar

| Tuş | Ne yapar |
|---|---|
| W A S D | Yürü (çapraz da olur) |
| Ok tuşları | O yöne ateş et; iki ok birlikte basılırsa çapraza |
| P | Duraklat / devam |
| M | Sesi aç / kapat |
| Enter | Başlık ekranından başla |
| R | Oyun bitince yeniden başla |
| Esc | Komut satırına dön |

## 2. Oyun

| Nesne | Ayrıntı |
|---|---|
| Böcek (kırmızı) | Bekçiye doğru yürür, 1 vuruşta ölür, 10 puan |
| Glitch (sarı) | Hızlı, ara sıra rastgele yöne zıplar, 20 puan (2. dalgadan itibaren) |
| Büyük böcek (mor) | Yavaş, 3 vuruşta ölür, 30 puan (2. dalgadan itibaren) |
| Altın | Böceklerden düşer, +50 puan, 8 saniye sonra kaybolur |
| Yama (mavi) | 10 saniye hızlı ateş |
| Dalga sonu | Dalga numarası × 100 puan |

Bekçinin 3 canı var. Bir böcek değince can gider, arena temizlenir ve bekçi 2 saniyeliğine
dokunulmaz olarak ortada yeniden doğar. En iyi skor, oyun kapatılıp açılsa da (bilgisayar yeniden
başlatılana kadar) saklanır.

## 3. Çekirdek açısından neyi gösteriyor?

| Parça | Nasıl kullanılıyor |
|---|---|
| **Klavye** | Yürürken ateş etmek için aynı anda birden çok tuşun **basılı** olduğunu bilmek gerekiyor. Çözülmüş tuş olayları (`keyboard_read_event`) yalnızca basmaları verdiği için oyun, piyanodaki gibi ham tuş kodlarını (`keyboard_pop_scancode`) okuyor: basma kodu tuşu basılı, bırakma kodu (`kod + 0x80`) bırakılmış yapıyor. Ok tuşları `0xE0` önekiyle geldiği için ayrı bir tabloda tutuluyor. |
| **Ekran** | Her kare RAM'deki ortak tampona (`demo_frame`, kar tanesi ve piyano ile paylaşılıyor) çizilip tek `fb_present` ile ekrana kopyalanıyor (çift tampon, titreme yok). Arena 16×16 karo ve her karo 16 mantıksal piksel; her mantıksal piksel ekranda 3×3 çiziliyor (768×768). |
| **Zaman** | Oyun mantığı sabit adımla, saniyede 60 adım ilerliyor. Adım süresi TSC sayacından (`arch_cycles`) hesaplanıyor. Çizim geride kalırsa en fazla 4 adım yetişiliyor. Zamanlayıcı kesmesi (E5) gerekmiyor. |
| **Ses** | Atış, vuruş, eşya, can kaybı ve dalga sonu kısa nota dizileri. Notalar beklemeden başlatılıyor (`arch_speaker_tone`); her adımda süresi dolan nota bir sonrakine geçiyor, dizi bitince hoparlör susturuluyor. Oyun bu yüzden ses çalarken donmuyor. |
| **Bellek** | Bellek ayırıcı (heap) yok. Mermiler (48), böcekler (48), eşyalar (8) ve parçacıklar (160) sabit boyutlu statik dizilerde. |
| **Matematik** | `-mgeneral-regs-only` nedeniyle float yok. Konumlar 1/16 piksel biriminde (sabit nokta). Çapraz hız `181/256 ≈ 1/√2` ile ölçekleniyor. Rastgelelik xorshift32, tohumu TSC. |

## 4. Kod

| Dosya | İçerik |
|---|---|
| `kernel/demo/bughunt.c` | Oyunun tamamı: haritalar, çarpışma, böcek davranışı, çizim, ses, ana döngü |
| `kernel/include/demo.h` | `bughunt_demo()` bildirimi |
| `kernel/shell/commands.c` | `oyun` komutu |
| `run.sh` | `make test`: komutun açıldığını ve Esc ile dönüldüğünü sınar |

Böcekler bekçiye doğru açgözlü yürür. İki eksende de bir çipe takılırsa kısa bir süre dik bir yöne
sapar ("wander"), sonra tekrar bekçiye yönelir. Üst üste binen böcekler hafifçe birbirinden itilir.

Test sırasında dalga süresini kısaltmak için `bughunt.c`'deki `WAVE_SECONDS` derlerken
değiştirilebilir (`-DWAVE_SECONDS=8`).
