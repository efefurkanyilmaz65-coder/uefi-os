# UEFI OS: Bare-Metal UEFI Önyükleyici ve İşlemci Kontrolü

Erzurum Teknik Üniversitesi, BMU407 Bitirme Projesi (2026-2027 Güz).
Danışman: Dr. Öğr. Üyesi Rüstem ÖZAKAR.

Kendi yazdığımız bir UEFI önyükleyici (`BOOTX64.EFI`) bellenimden kontrolü alır,
`ExitBootServices()` ile bellenimi kapatır ve libc'siz, sıfırdan yazılmış 64-bit
çekirdeğimizi çalıştırır. Çekirdek kendi fontuyla ekrana Türkçe yazı yazar ve
PS/2 klavyeden tuş okur.

## Hızlı başlangıç (WSL2 / Ubuntu)

```sh
cd ~/uefi-os          # /mnt/c altında DEĞİL, Linux tarafında çalışın
make                  # derle
make run              # QEMU penceresinde aç
make test             # ekransız otomatik test
```

VS Code: WSL eklentisiyle klasörü açın (`code .`). `Ctrl+Shift+B` derler,
"Tasks: Run Task" menüsünde `make run` / `make test` var.

## Klasör yapısı

```
uefi-os/
├── boot/uefi/            Önyükleyici (gnu-efi): kernel.elf'i yükler, boot_info'yu doldurur
├── include/              Önyükleyici ↔ çekirdek sözleşmesi (boot_info.h)
├── kernel/               Mimariden bağımsız çekirdek
│   ├── core/             kernel_main, panic, açılış testleri
│   ├── console/          Çıkış dağıtıcı (seri + ekran), ekran metin konsolu
│   ├── video/            Framebuffer çizimi, PSF font
│   ├── input/            Klavye katmanı
│   ├── lib/              Kendi libc'miz: string, kprintf, utf8
│   └── include/          Çekirdek başlıkları (arch.h = mimari arayüzü)
├── arch/x86_64/          x86_64'e özel kod
│   ├── boot/             entry.asm (_start)
│   ├── cpu/              İşlemci: GDT, TSS, IDT, istisnalar
│   ├── drivers/          Seri port, PS/2 klavye (PIC, PIT)
│   └── linker.ld, config.mk, x86_64.h
├── tools/                Derleme yardımcıları (sembol tablosu üretici)
├── docs/                 Sistem yapısı, aşama notları, plan, GitHub rehberi
├── .vscode/              Editör ayarları
├── Makefile
└── run.sh                QEMU başlatıcı ve test betiği
```

Kural: `kernel/` altındaki kod donanıma doğrudan dokunmaz; yalnızca
`kernel/include/arch.h` üzerinden `arch/` katmanını çağırır.

## Yeni komut eklemek

Komut kendi dosyasında yazılır ve tek satırla kaydedilir; `commands.c` ve `run.sh` değişmez:

```c
/* kernel/shell/saat.c */
#include "shell.h"
static void command_saat(const struct command_args *args) { /* ... */ }
SHELL_COMMAND(saat, "saat", command_saat, "Analog saati gösterir.");
```

Testi de kendi dosyasında durur: `tests/saat.sh` ([tests/README.md](tests/README.md)).
Böylece iki kişi aynı anda çalışırken aynı satırlara dokunmaz.

## Belgeler

| Belge | İçerik |
|---|---|
| [docs/Sistem_Yapısı.md](docs/Sistem_Yapısı.md) | Mimari kararlar, ortam, kurallar |
| [docs/ASAMA_2-4.md](docs/ASAMA_2-4.md) | Önyükleyiciden ekrandaki ilk yazıya (Aşama 2-4) |
| [docs/ADIM1_KLAVYE.md](docs/ADIM1_KLAVYE.md) | Girdi sistemi adım 1: PS/2'den tuş kodu okuma |
| [docs/ADIM2_ORTAK_ARAYUZ.md](docs/ADIM2_ORTAK_ARAYUZ.md) | Adım 2: Efe ve Eylem'in kodları arasındaki ortak arayüz, tuş kuyruğu |
| [docs/ADIM3_ISTISNALAR.md](docs/ADIM3_ISTISNALAR.md) | Adım 3: GDT, TSS, IDT, hata ekranı, fonksiyon adları ve çağrı yığını |
| [docs/ADIM4_TURKCE_Q.md](docs/ADIM4_TURKCE_Q.md) | Adım 4: Türkçe Q düzeni, değiştirici tuşlar, keyboard_read_event |
| [docs/ADIM5_KESMELER.md](docs/ADIM5_KESMELER.md) | Adım 5: PIC, PIT, imleç ve klavye kesmesi |
| [docs/DEMO_MENU.md](docs/DEMO_MENU.md) | Menü: bütün gösterimler tek ekranda (`menü` komutu) |
| [docs/DEMO_KAR_TANESI.md](docs/DEMO_KAR_TANESI.md) | Grafik gösterimi: dönen 3D kar tanesi (`make run DEMO=kar`) |
| [docs/DEMO_PIYANO.md](docs/DEMO_PIYANO.md) | Piyano: PIT ve PC hoparlörünü portlardan sürme, frekansı geri ölçme (`piyano` komutu) |
| [docs/DEMO_BOCEK_AVI.md](docs/DEMO_BOCEK_AVI.md) | Böcek Avı: devre kartı arenasında küçük bir oyun, aynı anda basılı tuşlar ve sabit adımlı oyun döngüsü (`oyun` komutu) |
| [docs/DEMO_ZAMAN.md](docs/DEMO_ZAMAN.md) | Zaman koridoru: çekirdeği kaydedip geçmişteki bir ana dönme (`zaman` komutu) |
| [docs/DEMO_RONTGEN.md](docs/DEMO_RONTGEN.md) | Röntgen: belleği bayt bayt, bit bit canlı izleme (`röntgen` komutu) |
| [docs/DEMO_OLUMSUZ.md](docs/DEMO_OLUMSUZ.md) | Ölümsüz: istisnalardan sonra kaldığı yerden devam eden çekirdek (`ölümsüz` komutu) |
| [docs/DEMO_AGIRCEKIM.md](docs/DEMO_AGIRCEKIM.md) | Ağır çekim: işlemciyi TF bitiyle komut komut durdurma (`ağırçekim` komutu) |
| [docs/DEMO_CEKIRDEKLER.md](docs/DEMO_CEKIRDEKLER.md) | Çekirdekler: diğer işlemci çekirdeklerini uyandırıp birlikte çizdirme (`çekirdekler` komutu) |
| [docs/DEMO_DERLE.md](docs/DEMO_DERLE.md) | Derle: yazılan formülü canlı makine koduna çevirme (`derle` komutu) |
| [docs/DEMO_HAPISHANE.md](docs/DEMO_HAPISHANE.md) | Hapishane: rastgele baytları kullanıcı kipinde çalıştırma (`hapishane` komutu) |
| [docs/PLAN_ASAMA5.md](docs/PLAN_ASAMA5.md) | Sıradaki iş: kesmeler, zamanlayıcı, Türkçe Q, komut satırı |
| [docs/GITHUB.md](docs/GITHUB.md) | Depoyu kurma ve günlük çalışma akışı |

## Ekip

| | Görev |
|---|---|
| Celal SONKA, Abdullah AKIN | B ekibi: firmware fazları (SEC/PEI/DXE) |
| Efe Furkan YILMAZ | A ekibi: kesme altyapısı (GDT/IDT), PIC, zamanlayıcı |
| Eylem ARSLAN | A ekibi: klavye, Türkçe Q düzeni, komut satırı |
