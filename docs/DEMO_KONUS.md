# konuş: bilgisayar kendini tanıtır

**Ne görüyoruz?** Ekranda bir yüz belirir, bilgisayar sesli konuşur. Ağız o anda çalınan sesin
dalgasıdır, altta söylenen cümle yazar. Enter yeniden konuşturur, Esc çıkar.
Açılır açılmaz konuşması için: `make run DEMO=konus`

**Projeyle bağı:** UEFI kapandıktan sonra ses kartını kullanacak hazır bir sürücü yok; sürücüyü
çekirdeğin içine biz yazdık.

**Nasıl çalışıyor?**
- `arch/x86_64/drivers/ac97.c`: PCI taranır, ses kartı bulunur. Sesi 32 parçalık bir listeyle
  belleğe koyarız; kart onu RAM'den kendisi okur (DMA).
- `kernel/demo/konus.c`: Kayıt çekirdeğe gömülüdür. Ağız ve altyazı, kartın "şu ana kadar
  çaldığım örnek" sayısına göre çizilir; bu yüzden sesle birlikte ilerler.
- Piyano farklıdır: o, tek ton üreten PC hoparlörünü kullanır.

**Kendi sesini koymak:** Depodaki kayıt espeak-ng ile üretilmiş deneme sesidir.
1. `./tools/ses_kaydi.sh kaydim.m4a` (ffmpeg gerekir)
2. `ses/konus.txt`: her satır `başladığı_milisaniye cümle`. Kendi kaydına göre düzelt.
3. `make run`

Kayıt en çok yaklaşık 30 saniye olabilir (çekirdek 8 MiB'ı aşarsa derleme durur ve söyler).

**Sınırı:** Sürücü AC'97 kartını tanır (QEMU'nun sanal kartı). Yeni bilgisayarlardaki HD Audio
için ayrı sürücü gerekir. Kart bulunamazsa yüz ve altyazı sessiz çalışır.

**Test:** `tests/konus.sh`, QEMU'nun dosyaya yazdığı sesin süresini ve sessiz olmadığını denetler.

**Hocaya:** "Bu sesi Windows ya da hazır bir sürücü çalmıyor hocam. Ses kartını kendi
çekirdeğimiz buldu ve kaydı ona kendisi veriyor."
