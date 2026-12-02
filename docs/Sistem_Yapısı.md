# UEFI OS — Sistem Yapısı

Sıfırdan yazılan, 64-bit bir işletim sistemi. Amaç öğrenmek:
koddaki önemli satırlara **Türkçe açıklayıcı yorum** eklenir.
Hazır bootloader/framework (GRUB, Limine, U-Boot, hazır OS iskeleti vb.) kullanılmaz.

## Hedef platformlar
Sistem iki ortamda çalışacak şekilde tasarlanır:

| Platform | Mimari | Amaç | Durum |
|---|---|---|---|
| **PC / QEMU** | x86_64, UEFI (OVMF) | Geliştirme, hızlı test, GDB ile debug | Aktif |
| **Raspberry Pi** | aarch64 (ARMv8) | Gerçek donanımda çalıştırma | **Model ve boot yöntemi henüz kararlaştırılmadı** |

- Pi modeli (3 / 4 / 5) ve Pi tarafındaki boot yöntemi (aarch64 UEFI firmware ile mi,
  yoksa bare-metal `kernel8.img` ile mi) karar verildiğinde bu dosya güncellenecek.
  O zamana kadar Pi'ye özgü kod yazılmaz; ama yazılan kod Pi'ye taşınabilir olacak
  şekilde düzenlenir (aşağıdaki taşınabilirlik kuralları).
- Pi kodu da önce QEMU'da (`qemu-system-aarch64`) test edilir, sonra gerçek karta geçilir.

## Proje planı
- [x] Aşama 0: Hello World EFI uygulaması, QEMU+OVMF'de çalışır (x86_64)
- [x] Aşama 1: UEFI memory map ve GOP framebuffer bilgisini alma (x86_64)
- [x] Aşama 2: Kernel'i yükleme, ExitBootServices(), kontrolü kernel'e devretme (x86_64)
- [x] Aşama 3: Freestanding C kernel ortamı (libc yok); ortak kod / mimariye özel kod ayrımı
- [x] Aşama 4: Framebuffer üzerinden yazı yazma
- [~] Aşama 5: Kesmeler (plan: docs/PLAN_ASAMA5.md). GDT, TSS, IDT ve istisnalar tamam (docs/ADIM3_ISTISNALAR.md); PIC, PIT, IRQ sırada (x86_64: GDT/IDT · aarch64: exception vector table, GIC)
- [ ] Aşama 6-7: Fiziksel bellek yöneticisi, heap
- [~] Aşama 8: Klavye girişi (x86_64: PS/2 · Pi: UART/USB — karara bağlı). Adım 1 (yoklama ile tuş kodu okuma) bitti; devamı docs/PLAN_ASAMA5.md
- [ ] Aşama P: Raspberry Pi portu — model ve boot yöntemi kararından sonra planlanacak

**Her aşama bitince dur, özet ver ve kullanıcı onayı olmadan sonraki aşamaya geçme.**

## Taşınabilirlik kuralları
- Kernel'in çekirdek mantığı (bellek yöneticisi, heap, yazı çizimi, veri yapıları)
  mimariden bağımsız C ile yazılır; `asm`, port I/O, özel register erişimi buraya girmez.
- Mimariye özel her şey (giriş kodu, kesmeler, sayfa tabloları, port I/O, MMIO cihazları)
  `arch/<mimari>/` altında, ortak bir arayüzün arkasında durur.
- Bootloader kernel'e **platformdan bağımsız bir boot bilgi yapısı** verir
  (memory map, framebuffer adresi/boyutu/pitch, varsa ACPI/DTB adresi).
  Kernel firmware'e (UEFI vb.) doğrudan bağımlı olmaz.
- Sabit genişlikli tipler (`uint64_t` vb.) kullanılır; `long` boyutuna, endian'a
  veya x86'ya özgü davranışa güvenilmez.
- Seri port çıktısı (x86_64: COM1 · aarch64: PL011 UART) her iki platformda
  temel debug kanalıdır.

## Klasör yapısı (02.12.2026 düzeni)
Her klasör tek bir konuya ayrıldı. Yeni dosya, konusunun klasörüne konur; Makefile
`kernel/` ve `arch/<mimari>/` altındaki tüm alt klasörleri `find` ile tarar, yani yeni bir
alt klasör (ör. `kernel/shell/`) açmak için Makefile'a dokunmak gerekmez.
```
boot/uefi/              UEFI bootloader (x86_64: BOOTX64.EFI)
include/                Bootloader ile kernel'in ortak başlıkları (boot_info.h)
kernel/                 Mimariden bağımsız kernel kodu
  core/                 main.c (kernel_main), panic.c, selftest.c
  console/              console.c (çıkış dağıtıcı), fbcon.c (ekran metin konsolu)
  video/                fb.c (piksel çizimi), font.c, font_data.c (gömülü font)
  input/                keyboard.c (tuş kodu → karakter, Türkçe Q)
  lib/                  libc yerine geçen kütüphane (string, kprintf, utf8)
  include/              Tüm kernel başlıkları (arch.h = mimari arayüzü)
arch/x86_64/            x86_64'e özel kod
  boot/                 entry.asm (_start)
  cpu/                  cpu.c, gdt.c, idt.c, isr.asm, exception.c
  drivers/              serial.c (COM1), ps2kbd.c (8042) (ileride pic.c, pit.c)
  linker.ld, config.mk, x86_64.h (iç başlık: inb/outb)
arch/aarch64/           aarch64'e özel kod (ileride)
platform/rpi/           Raspberry Pi'ye özel kod (karar sonrası)
tools/                  Derleme yardımcıları (gen_ksyms.sh: sembol tablosu)
docs/                   Belgeler (bu dosya, aşama notları, plan)
.vscode/                VS Code ayarları (IntelliSense, görevler)
build/<mimari>/         Derleme çıktıları (depoya girmez)
```
Makefile hedefi `ARCH` değişkeniyle seçilir (varsayılan `x86_64`), ör. `make ARCH=aarch64`.
Mimariye özel derleme ayarları `arch/<mimari>/config.mk` içindedir (derleyici bayrakları,
assembler, EFI dosya adı); yeni mimari = yeni config.mk + `arch.h` arayüzünün uygulaması.

## Mimari kararlar
- PC tarafı: UEFI (BIOS/MBR yok). UEFI zaten 64-bit long mode'da başlar.
- Bootloader: kendi yazdığımız EFI uygulaması (BOOTX64.EFI), gnu-efi ile.
- Kernel dili: C (freestanding) + gerekirse assembly (x86_64: NASM · aarch64: GNU as).
- x86_64 için sistem gcc + gnu-efi; ayrı cross-compiler kullanılmıyor.
- aarch64 için cross-compiler gerekecek (ör. `gcc-aarch64-linux-gnu` veya clang/lld);
  seçim Pi kararıyla birlikte yapılacak.
- Test: QEMU (+ OVMF), GDB ile debug.
- Disk imajı/dd yok: `build/x86_64/esp/` klasörü QEMU'ya `-drive file=fat:rw:...,format=raw`
  ile verilir. OVMF pflash ile bağlanır (CODE salt okunur, VARS'ın build/ kopyası).

## Ortam
- **WSL2** (çekirdek `6.18.54.1-microsoft-standard-WSL2`). Aşama 0'da WSL1 sanılmıştı.
- `/dev/kvm` mevcut ama kullanıcı `kvm` grubunda olmadığı için yazılamıyor → QEMU şimdilik
  **TCG** ile çalışır. KVM için kullanıcı: `sudo usermod -aG kvm $USER` + WSL'i yeniden başlatma
  (run.sh KVM yazılabilirse otomatik kullanır).
- gcc 15.2, binutils 2.46, nasm 3.01, QEMU 10.2.1, gdb 17.1, gnu-efi 4.0.0, ovmf 2025.11.
- OVMF: `/usr/share/OVMF/OVMF_CODE_4M.fd`, `/usr/share/OVMF/OVMF_VARS_4M.fd`
- gnu-efi: `/usr/include/efi`, `/usr/lib/{crt0-efi-x86_64.o,elf_x86_64_efi.lds,libefi.a,libgnuefi.a}`
- binutils 2.46'da `objcopy --target efi-app-x86_64` YOK → `-O pei-x86-64 --subsystem=10` kullan.
- **gnu-efi ABI:** Debian'ın `libefi.a`'sı `GNU_EFI_USE_MS_ABI` ile derlenmiş (EFIAPI fonksiyonları
  `CopyMem`, `SetMem` vb. ms_abi). Bootloader `-DGNU_EFI_USE_MS_ABI` ile derlenmeli;
  `-DEFI_FUNCTION_WRAPPER` ile bu fonksiyonlar yanlış register'lardan argüman okur (sessiz bellek bozulması).
  `efi_main` ise libgnuefi'nin `_entry`'si tarafından System V ile çağrılır → `EFIAPI` YAZILMAZ.
- **Henüz kurulu değil (Pi aşamasında gerekecek):** aarch64 cross-compiler,
  `qemu-system-aarch64`, aarch64 UEFI firmware (AAVMF/edk2-aarch64; UEFI yolu seçilirse).
- sudo şifresi girilemez; eksik paket olursa kurulum komutunu kullanıcıya ver.

## Yapı ve komutlar
- `boot/uefi/main.c` — UEFI bootloader: ESP'den `\kernel.elf`'i okur, ELF segmentlerini yükler,
  `struct boot_info`'yu doldurur, `ExitBootServices()` çağırıp kernel'e atlar (System V, RDI = boot_info).
- `include/boot_info.h` — Bootloader/kernel sözleşmesi (memory map, framebuffer renk maskeleri, ACPI RSDP, DTB).
  UEFI memory map'i sade tiplere çevrilip bitişik bölgeler birleştirilir (~118 girdi → ~36 bölge).
  BootServices/Loader bölgeleri `MEM_BOOTLOADER_RECLAIMABLE`: firmware sayfa tabloları, GDT/IDT ve
  boot_info orada; kernel kendi yapılarını kurmadan bunları kullanmamalı.
- Kernel, mimariye özel: `arch/x86_64/boot/entry.asm` (cli, cld, .bss sıfırlama, 16 KiB yığın,
  `kernel_main` çağrısı), `linker.ld` (0x100000'a bağlı; `__kernel_start/end`, `__bss_start/end`),
  `drivers/serial.c` (COM1), `drivers/ps2kbd.c` (PS/2 klavye, yoklama), `cpu/cpu.c` (`arch_early_init`, `arch_halt`), `x86_64.h` (iç başlık: inb/outb).
- Kernel, ortak: `core/main.c` (`kernel_main`), `console/console.c` (çıkış dağıtıcı: seri + fbcon),
  `core/panic.c` (`panic()`/`kassert()`), `video/fb.c` (framebuffer çizimi), `core/selftest.c` (açılışta
  kprintf/string/utf8/font testleri; başarısızsa panic), `lib/string.c`, `lib/kprintf.c`, `lib/utf8.c`.
- Ekran konsolu: `video/font.c` (PSF1/PSF2 ayrıştırıcı, Unicode tablosundan sıralı kod noktası→glif
  eşlemesi, yoksa U+FFFD/'?' yedek glifi), `video/font_data.c` (fontu `.incbin` ile .rodata'ya gömer),
  `console/fbcon.c` (hücre ızgarası; UTF-8, \n \r \t \b, kaydırmada yalnızca değişen hücreler çizilir,
  ANSI SGR renkleri 30-37/40-47/90-97/100-107/0/1/22/39/49; `fbcon.h`'ta ANSI_* makroları).
  Statik sınır 256x128 hücre. İmleç henüz çizilmiyor (klavye aşamasında).
- Font: `FONT_SRC` (varsayılan `/usr/share/consolefonts/Lat15-Terminus16.psf.gz`, console-setup-linux
  paketi; Terminus = SIL OFL 1.1). Derlemede `build/<mimari>/font.psf`'e açılır, depoya kopyalanmaz.
  `make FONT_SRC=...` ile değiştirilebilir (PSF2 ör. `Lat15-Terminus20x10.psf.gz` sınandı).
  Lat2-* fontlarında ğ/ı/İ YOK; Türkçe için Lat15-* veya Uni2-* kullan.
- **libc yok kuralı derleyiciyle zorlanır:** kernel `-nostdinc -isystem $(gcc -print-file-name=include)`
  ile derlenir; `<stdio.h>` gibi glibc başlıkları bulunamaz. Yalnızca gcc'nin freestanding başlıkları
  (stdint/stddef/stdarg/stdbool) kullanılır; `limits.h` kullanma (sistem limits.h'ını çağırır).
- `kprintf` formatı: `%[-0#][genişlik|*][.hassasiyet|.*][hh|h|l|ll|z][d i u x X o c s p %]`;
  `format(printf)` özniteliğiyle gcc tip denetimi yapar. `%p` = `0x` + 16 basamak.
  selftest beklentileri glibc `snprintf` ile karşılaştırılarak doğrulandı.
  Kernel belleği UEFI'den OS tipi `0x80000000` ile ayrılır (memory map'te `Kernel` olarak görünür).
- `Makefile` — `make` (derle), `make run` (pencereli), `make test` (headless), `make clean`
- `run.sh` — QEMU başlatıcı. `--test` modunda seri port logunda (`build/x86_64/serial.log`)
  beklenen yazıyı (kernel'in yazdığı satır) arar, monitörden `screendump` ile
  `build/x86_64/screen.png` alır.
  Doğrulamada screen.png'yi görsel olarak da kontrol et.
- Kernel ekrana renkli başlık (Türkçe harfler, kutu karakterleri, 16 renk paleti), selftest
  sonucu ve bellek haritasını yazar (harita ekrana sığmaz → kaydırma sınanır). Başlık ekrandan
  kaydığı için görsel kontrolde bellek haritası geçici olarak kapatılabilir. Parlak renkler
  (55FFFF vb.) küçük ölçekte beyaz gibi görünür; şüphede PNG'deki piksel değerlerine bak.
- QEMU (q35, 256M) referans değerleri: GOP 1280x800 BGRX, framebuffer 0x80000000;
  memory map ~118 girdi. Reserved/MMIO girdileri (ör. 0xE0000000 PCIe ECAM) RAM değildir.

## Raspberry Pi'ye kurulum (karar sonrası detaylanacak)
- Claude yalnızca `build/` altında SD kartın FAT boot bölümüne kopyalanacak dosyaları üretir.
- SD karta kopyalama/yazma işlemini **kullanıcı kendisi elle** yapar.
- Pi'de debug için USB-TTL seri kablo (UART) önerilir; ekran çıkışı ikincil doğrulamadır.

## Kurallar
- Gerçek disk aygıtlarına (/dev/sd*, /dev/nvme*, SD kart vb.) asla yazma.
  Gerçek donanıma (Pi dahil) Claude hiçbir şey yazmaz; bunu kullanıcı yapar.
- Proje klasörü dışındaki dosyaları değiştirme.
- Hata olursa tahminle kod değiştirme; önce çıktı ve logları analiz et, nedenini açıkla, sonra düzelt.
- Pi modeli ve boot yöntemi kararlaştırılmadan Pi'ye özgü kod yazma.
