# Piyano: PC hoparlörü ve düşen notalar

**Çalıştırmak için:** `make run`, sonra komut satırına `piyano` yazın. Esc ile komut satırına dönülür.

Ses kartı sürücüsü yok. İşlemci, anakarttaki PIT zamanlayıcısının 2. kanalını I/O portlarından
programlıyor; kanal bir kare dalga üretiyor, port `0x61` bu dalgayı PC hoparlörüne bağlıyor.
Bu gösterimin amacı **donanım kontrolünü görünür yapmak**. Ekranın üstünde üç panel var:

| Panel | Ne gösteriyor |
|---|---|
| **Frekans** | İstenen frekans; PIT'in tam sayı böleniyle üretebildiği frekans (`1193182 / bölen`); ve **ölçülen** frekans |
| **Port G/Ç** | Son notada işlemcinin yaptığı port yazmaları, açıklamalarıyla: `outb 0x43 ← 0xB6`, `0x42` (bölenin iki baytı), `0x61` |
| **Ham tuş kodları** | Klavyeden gelen baytlar (scancode set 1): basma, bırakma (`0x23` / `0xA3`), `0xE0` öneki |

**Geri ölçüm** bu gösterimin en önemli kısmı: yalnızca "şu frekansı yazdım" demiyoruz, donanımın
gerçekten o frekansı ürettiğini ölçüyoruz. Her nota başladığında PIT kanal 2'nin çıkış biti
(port `0x61`, bit 5) sürekli okunuyor, yükselen kenarlar TSC ile zamanlanıyor:
`frekans = (kenar sayısı − 1) / (son kenar − ilk kenar)`. QEMU'daki ölçümler:

| Nota | İstenen | Bölen | PIT'in ürettiği | Ölçülen |
|---|---|---|---|---|
| La4 | 440,00 Hz | 2712 | 439,96 Hz | 439,94 Hz |
| Do3 | 130,81 Hz | 9121 | 130,81 Hz | 130,81 Hz |
| Re#5 | 622,26 Hz | 1917 | 622,42 Hz | 622,33–622,38 Hz |

İstenen ile üretilen arasındaki fark bölenin tam sayı olmasından geliyor (Re#5'te 0,16 Hz). Üretilen ile
ölçülen arasındaki fark ise %0,01'in altında. Sağ üstteki yeşil çizgi hoparlöre giden sinyalin
10 ms'lik görüntüsü.

## 1. Tuşlar

Türkçe Q klavyede tuşun **yeri** önemli:

| Tuşlar | Görev |
|---|---|
| `A S D F G H J K L Ş İ ,` | Beyaz tuşlar: Do Re Mi Fa Sol La Si Do Re Mi Fa Sol |
| `W E` · `T Y U` · `O P` · `Ü` | Siyah tuşlar (diyezler); gerçek piyanodaki gibi iki beyaz tuşun arasında |
| `Z` / `X` | Bir oktav aşağı / yukarı (3–5) |
| `1` | Zamanlama testi: Mozart, *Rondo alla Turca*. Notalar yukarıdan düşer, tuşa değdiği anda çalar |
| `Boşluk` | Çalan parçayı durdurur |
| `Esc` | Hoparlörü susturur, konsola döner |

Klavyeden basılan notalar turuncu renkte tuştan yukarı yükselir. Parça çalarken de tuşlara basılabilir;
klavye her zaman öncelikli.

## 2. Dosyalar

| Dosya | Durum | Ne yapıyor |
|---|---|---|
| `arch/x86_64/drivers/pcspk.c` | **yeni** | PC hoparlörü: PIT kanal 2'yi kare dalga moduna (mod 3) kurar, port `0x61` ile açar/kapatır; çıkış bitini okur; yapılan port yazmalarını kaydeder |
| `kernel/include/arch.h` | değişti | `arch_speaker_tone`, `arch_speaker_divisor`, `arch_speaker_off`, `arch_speaker_level`, `arch_speaker_trace` |
| `kernel/demo/piano.c` | **yeni** | Paneller, geri ölçüm, nota şeridi, osiloskop, tuş eşlemesi, zamanlama testi |
| `kernel/demo/canvas.c` | **yeni** | Demoların ortak 4 MiB'lık çizim tamponu |
| `kernel/demo/snowflake.c` | değişti | Kendi tamponu yerine ortak tamponu kullanıyor |
| `kernel/include/demo.h` | değişti | `piano_demo()`, ortak tampon |
| `kernel/shell/commands.c` | değişti | `kar` ve `piyano` komutları |
| `run.sh` | değişti | QEMU'da hoparlör sesini bilgisayarın hoparlörüne verir (aşağıya bakın) |

## 3. Nasıl çalışıyor

**Ses.** `arch_speaker_tone(centi_hz)` frekansı yüzde bir Hz cinsinden alır (44000 = 440 Hz); böylece
float kullanmadan 261,63 Hz gibi değerler doğru hesaplanır. 4. oktavın 12 notası bir tabloda; bir oktav
yukarısı frekansın iki katı olduğu için diğer oktavlar bit kaydırmayla bulunur. Tek ses var (hoparlör
aynı anda tek frekans çalar): birden çok tuş basılıysa en son basılan duyulur.

**Tuşlar.** Komut satırı `keyboard_read_event` kullanıyor, ama o yalnızca basmaları veriyor. Piyanonun tuşun
**bırakıldığını** da bilmesi gerekiyor (bırakınca ses kesilmeli). Bu yüzden ham tuş kodları
(`keyboard_pop_scancode`, scancode set 1) okunuyor: kodun en yüksek biti 1 ise tuş bırakılmış demek.
Basılı tutunca klavyenin gönderdiği tekrarlar yok sayılıyor.

**Zamanlama.** TSC ile (`arch_cycles`). Ekran saniyede 60 kez çiziliyor; iki kare arasında tuşlar ve ses
sürekli yoklanıyor, böylece notalar 16 ms'lik kare süresine bağlı kalmıyor ve ritim kaymıyor.
Zamanlayıcı kesmesi (E5) gerekmiyor.

**Parça.** Mozart'ın 11. Piyano Sonatı'nın (K. 331, 1783) "Alla Turca" bölümünün başı: sağ el ezgisi,
tek sesli ve sadeleştirilmiş. `{nota, onaltılık sayısı}` dizisi olarak saklanıyor; bir onaltılık 115 ms.
Notalar birbirine yapışmasın diye her nota sürenin %80'i kadar çalıyor. Bu parça süs olsun diye değil,
zamanlamayı sınamak için var: hızlı onaltılık notalarda ritmin kayması kulakla hemen fark ediliyor.

**Ölçüm sırasında** (nota başına en fazla 40 ms) ekran bekler; notaların zamanı mutlak saatten
hesaplandığı için ritim kaymaz. Port `0x61`'e yazılan değerde bit 4 ve 5'in de görünmesi normal:
yazmadan önce port okunuyor, okunan değerde bu iki bit (yenileme sayacı ve PIT çıkışı) bulunabiliyor.
Bu bitler salt okunur, yazmanın etkisi yok.

## 4. QEMU'da ses

QEMU hoparlörün sesini bir ses sürücüsüne bağlamazsa piyano **sessiz** çalışır (ekranda her şey yine olur).
`run.sh` bunu kendisi ayarlıyor:

- WSL2'de WSLg bir PulseAudio sunucusu sağlıyor (`PULSE_SERVER` değişkeni). Varsa `-audiodev pa` ile
  hoparlör Windows'un sesine bağlanır. `make run` çıktısında `Ses (PC hoparlörü): pa` yazar.
- Ses gelmezse başka sürücü denenebilir: `SES=sdl make run` ya da `SES=alsa make run`.
- Kapatmak için: `SES=yok make run`. `make test` sesi hep kapalı çalıştırır.

Test: QEMU'nun sesi bir WAV dosyasına kaydedildi (`-audiodev wav`) ve frekans analiziyle incelendi;
La4 tuşu 440 Hz, parçanın notaları sırasıyla doğru (Si4 La4 Sol#4 La4 Do5 ...) çıktı.

## 5. Gerçek donanımda

Birçok masaüstü anakartta hoparlör ya da "buzzer" bağlantısı hâlâ var. Dizüstülerin bir kısmında PC
hoparlörü ses kartına yönlendirilmiş, bir kısmında hiç yok; o zaman piyano sessiz çalışır, ekran yine
çalışır. Port `0x61` ve PIT her x86 bilgisayarda bulunduğu için hiçbir şey çökmez.

## 6. Plana etkisi ve sonraki adım

E5 görevi (PIT, 100 Hz zamanlayıcı) PIT'in **0. kanalını** kullanacak; piyano **2. kanalı** kullanıyor,
ikisi birbirini etkilemez. TSC ölçümü (`tsc.c`) de 2. kanalı kullanıyor ama yalnızca ilk çağrıda bir kez;
piyano açılırken önce o ölçümü bitiriyor.

Ortak tampon sayesinde piyano çekirdeği büyütmedi: kar tanesinin 4 MiB'lık tamponu artık iki demoda ortak.

**Sonraki adım (E5 ve E7 bitince):** piyano şu an her şeyi yoklamayla yapıyor. Tuşlar IRQ1'den, nota
zamanlaması PIT'in IRQ0'ından gelecek şekilde değiştirilecek. Böylece piyano kesmelerin çalıştığının
görünür testi olur; yoklamalı ve kesmeli hallerde işlemcinin ne kadar meşgul olduğu karşılaştırılabilir.
