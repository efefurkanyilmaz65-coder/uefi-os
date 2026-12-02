# UEFI OS — Aşama 2, 3 ve 4

### Bootloader'dan ekrandaki ilk yazıya

Bu belge, sıfırdan yazdığımız işletim sisteminin üç aşamasını anlatır:

| Aşama | Konu | Sonuç |
|---|---|---|
| **2** | Kernel'i yükleme, `ExitBootServices()`, kontrolü kernel'e devretme | Firmware'den bağımsız çalışan ilk kernel kodu |
| **3** | Freestanding C ortamı, ortak kod / mimari kodu ayrımı | Kendi `kprintf`'imiz, `panic`'imiz, string kütüphanemiz |
| **4** | Framebuffer üzerinden yazı yazma | Türkçe karakterli, renkli, kayan bir ekran konsolu |

Her bölüm önce **neyi neden yaptığımızı**, sonra **nasıl yaptığımızı**, en sonda da
**nasıl doğruladığımızı** anlatır. Kod parçaları projedeki gerçek koddan alınmıştır.

---

## İçindekiler

- [Büyük resim: Açılıştan ekrana](#büyük-resim-açılıştan-ekrana)
- [Aşama 2 — Kernel'e devir](#aşama-2--kernele-devir)
  - [2.1 Kernel dosyası: ELF](#21-kernel-dosyası-elf)
  - [2.2 Dosyayı ESP'den okumak](#22-dosyayı-espden-okumak)
  - [2.3 ELF'i belleğe yüklemek](#23-elfi-belleğe-yüklemek)
  - [2.4 boot_info: Bootloader ile kernel arasındaki sözleşme](#24-boot_info-bootloader-ile-kernel-arasındaki-sözleşme)
  - [2.5 ExitBootServices: Firmware'e veda](#25-exitbootservices-firmwaree-veda)
  - [2.6 Kernel'e atlamak](#26-kernele-atlamak)
  - [2.7 Hata hikâyesi: Kernel neden belleğe hiç kopyalanmadı?](#27-hata-hikâyesi-kernel-neden-belleğe-hiç-kopyalanmadı)
- [Aşama 3 — Freestanding kernel ortamı](#aşama-3--freestanding-kernel-ortamı)
  - [3.1 Hosted ve freestanding](#31-hosted-ve-freestanding)
  - [3.2 C'nin çalışması için gereken zemin](#32-cnin-çalışması-için-gereken-zemin)
  - [3.3 Kendi string kütüphanemiz](#33-kendi-string-kütüphanemiz)
  - [3.4 kprintf: printf'i sıfırdan yazmak](#34-kprintf-printfi-sıfırdan-yazmak)
  - [3.5 panic ve kassert](#35-panic-ve-kassert)
  - [3.6 Ortak kod ve mimari kodu ayrımı](#36-ortak-kod-ve-mimari-kodu-ayrımı)
  - [3.7 Kendini sınayan kernel](#37-kendini-sınayan-kernel)
- [Aşama 4 — Framebuffer metin konsolu](#aşama-4--framebuffer-metin-konsolu)
  - [4.1 Bir harf aslında nedir? PSF fontları](#41-bir-harf-aslında-nedir-psf-fontları)
  - [4.2 Fontu kernel'e gömmek](#42-fontu-kernele-gömmek)
  - [4.3 Karakterden glife: Unicode tablosu](#43-karakterden-glife-unicode-tablosu)
  - [4.4 UTF-8 çözücü](#44-utf-8-çözücü)
  - [4.5 Glifi ekrana çizmek](#45-glifi-ekrana-çizmek)
  - [4.6 Metin konsolu: fbcon](#46-metin-konsolu-fbcon)
  - [4.7 Renkler: ANSI escape kodları](#47-renkler-ansi-escape-kodları)
  - [4.8 Doğrulama](#48-doğrulama)
- [Derleme ve çalıştırma](#derleme-ve-çalıştırma)
- [Dosya haritası](#dosya-haritası)
- [Öğrendiklerimiz](#öğrendiklerimiz)
- [Küçük sözlük](#küçük-sözlük)

---

## Büyük resim: Açılıştan ekrana

Aşama 1'in sonunda elimizde, firmware'in (OVMF) çalıştırdığı ve ekrana bilgi yazan
bir EFI uygulaması vardı. Ama o hâlâ **firmware'in içinde yaşayan bir misafirdi**:
yazı yazmak için firmware'in `Print`'ini, bellek için firmware'in `AllocatePool`'unu
kullanıyordu.

Aşama 2–4'ün amacı, makinenin kontrolünü firmware'den tamamen alıp **kendi
kodumuza** vermek ve o kodun kendi başına ekrana yazı yazabilmesini sağlamaktır.

```
 ┌───────────────────────────────────────────────────────────────────────┐
 │ 1. OVMF (UEFI firmware)                                               │
 │    Donanımı hazırlar, 64-bit moda geçer, ESP'deki BOOTX64.EFI'yi      │
 │    bulup çalıştırır.                                                  │
 └──────────────────────────────┬────────────────────────────────────────┘
                                ▼
 ┌───────────────────────────────────────────────────────────────────────┐
 │ 2. Bootloader (boot/uefi/main.c → BOOTX64.EFI)          ◄── Aşama 2   │
 │    • \kernel.elf'i ESP'den okur, segmentlerini 0x100000'a yükler      │
 │    • Framebuffer, ACPI, bellek haritası → struct boot_info            │
 │    • ExitBootServices()  ── firmware servisleri artık YOK ──          │
 │    • kernel'in giriş noktasına atlar (RDI = boot_info)                │
 └──────────────────────────────┬────────────────────────────────────────┘
                                ▼
 ┌───────────────────────────────────────────────────────────────────────┐
 │ 3. arch/x86_64/entry.asm  (_start)                      ◄── Aşama 3   │
 │    cli, cld, .bss'i sıfırla, kendi yığınına geç, kernel_main'i çağır  │
 └──────────────────────────────┬────────────────────────────────────────┘
                                ▼
 ┌───────────────────────────────────────────────────────────────────────┐
 │ 4. kernel/main.c  (kernel_main)                         ◄── Aşama 3-4 │
 │    seri port → boot_info doğrulama → font + framebuffer konsolu →     │
 │    selftest → boot bilgilerini ekrana ve seri porta yaz               │
 └───────────────────────────────────────────────────────────────────────┘
```

---

# Aşama 2 — Kernel'e devir

**Hedef:** Bootloader ayrı bir dosyadaki kernel'i belleğe yüklesin, firmware'i
kapatsın ve kontrolü kernel'e versin. Kernel de firmware'e hiç dokunmadan
çalıştığını kanıtlasın.

Bunun için kernel'in bilmesi gereken her şeyin (ekran nerede, hangi bellek boş)
firmware kapanmadan önce toplanıp kernel'e **bir paket hâlinde** verilmesi gerekir.
Bu paketin adı `struct boot_info`.

## 2.1 Kernel dosyası: ELF

Kernel, Linux dünyasının standart çalıştırılabilir dosya formatı olan **ELF**
olarak derlenir. Bir ELF dosyasında bizi ilgilendiren iki şey vardır:

1. **ELF başlığı:** Dosyanın gerçekten ELF olduğunu (`0x7F 'E' 'L' 'F'`), 64 bit
   olduğunu, hangi işlemci için derlendiğini ve **giriş noktasının adresini** söyler.
2. **Program başlıkları (segmentler):** "Dosyanın şu kısmını belleğin şu adresine
   koy" talimatlarıdır. Yükleyici yalnızca `PT_LOAD` tipindekilerle ilgilenir.

Kernel'in bellekteki yerleşimini `arch/x86_64/linker.ld` belirler:

```ld
PHDRS
{
    text   PT_LOAD FLAGS(5);   /* R-X: kod */
    rodata PT_LOAD FLAGS(4);   /* R--: sabit veriler */
    data   PT_LOAD FLAGS(6);   /* RW-: değişkenler + .bss */
}

SECTIONS
{
    . = 0x100000;              /* Kernel 1 MiB adresinden başlar */
    ...
}
```

**Neden 0x100000 (1 MiB)?** OVMF'nin bellek haritasına baktığımızda
`0x100000 – 0x800000` aralığının boş (Conventional) RAM olduğunu gördük. Ayrıca
1 MiB altı, PC dünyasında tarihsel olarak BIOS, VGA ve ROM alanlarıyla dolu bir
bölgedir; oradan uzak durmak iyi bir alışkanlıktır.

Derlenen kernel'in segmentleri `readelf -l build/x86_64/kernel.elf` ile görülebilir:

```
  Type    Offset    VirtAddr            PhysAddr            FileSiz  MemSiz   Flg
  LOAD    0x001000  0x0000000000100000  0x0000000000100000  ...      ...      R E
  LOAD    ...       0x0000000000102000  ...                 ...      ...      R
  LOAD    ...       0x0000000000103000  ...                 0x000000 0x004000 RW
```

Son satırdaki `FileSiz = 0`, `MemSiz = 0x4000` ilginçtir: bu `.bss` bölümüdür.
Dosyada hiç yer kaplamaz (içi zaten sıfır olacak), ama bellekte 16 KiB yer ister.
Yükleyicinin bu farkı **sıfırla doldurması** gerekir.

> **Not:** Bootloader, sistemdeki `<elf.h>`'ı kullanmaz, çünkü o glibc'ye ait bir
> başlıktır ve başka glibc başlıklarını da çeker. İhtiyacımız olan birkaç yapıyı
> `boot/uefi/elf.h` içinde ELF spesifikasyonundan kendimiz tanımladık.

## 2.2 Dosyayı ESP'den okumak

UEFI'de "dosya aç" diye tek bir fonksiyon yoktur; bir **protokol zinciri**
izlenir:

```
ImageHandle  (firmware'in bize verdiği kimlik)
     │  HandleProtocol(LoadedImageProtocol)
     ▼
EFI_LOADED_IMAGE        "Hangi aygıttan yüklendin?" → DeviceHandle
     │  HandleProtocol(FileSystemProtocol)
     ▼
EFI_SIMPLE_FILE_SYSTEM  O aygıtın dosya sistemi (FAT)
     │  OpenVolume()
     ▼
Kök dizin  ──Open("\kernel.elf")──►  Dosya  ──GetInfo()──► boyut
                                          └──Read()─────► içerik
```

Burada UEFI'nin sık kullanılan bir kalıbı tekrar karşımıza çıkar: **"önce boyutu
sor, sonra yer ayır"**. `EFI_FILE_INFO` yapısının sonunda dosya adı bulunduğu için
boyutu değişkendir; `GetInfo`'yu önce boş tamponla çağırırız, `EFI_BUFFER_TOO_SMALL`
ile birlikte gereken boyutu öğreniriz, o kadar yer ayırıp tekrar çağırırız.

## 2.3 ELF'i belleğe yüklemek

`load_elf()` fonksiyonu üç adımda çalışır:

**1. Doğrulama:** Yanlış bir dosyaya atlamaktansa erken hata vermek çok daha iyidir.
Kontrol edilenler: sihirli baytlar, 64 bit, little-endian, `ET_EXEC` (sabit adresli
çalıştırılabilir), `EM_X86_64`, program başlıklarının dosya içinde kalması ve
giriş noktasının segmentlerden birinin içinde olması.

**2. Tek parça bellek ayırma:** Tüm `PT_LOAD` segmentlerini kapsayan en küçük
aralık bulunur ve **tek seferde** ayrılır:

```c
EFI_PHYSICAL_ADDRESS base = lo & ~(UINT64)(EFI_PAGE_SIZE - 1);
UINTN pages = EFI_SIZE_TO_PAGES(hi - base);
status = uefi_call_wrapper(BS->AllocatePages, 4, AllocateAddress,
                           (UINTN)KERNEL_MEMORY_TYPE, pages, &base);
```

- `AllocateAddress`: "Bana **tam olarak bu** fiziksel adresi ver." Bölge doluysa
  hata döner. Kernel sabit adrese bağlandığı için başka seçeneğimiz yok.
- Neden tek parça? İki segment aynı 4 KiB sayfayı paylaşırsa ikinci ayırma
  "bu sayfa zaten dolu" diye başarısız olurdu.
- `KERNEL_MEMORY_TYPE = 0x80000000`: UEFI, `0x80000000` ve üstündeki bellek
  tiplerini işletim sistemine bırakır. Kendi tipimizi kullanınca kernel'in bölgesi
  bellek haritasında bootloader'ın kendi kodundan (`EfiLoaderCode`) ayırt edilebilir
  ve kernel bunu "Kernel" diye görür.

**3. Sıfırla ve kopyala:** Önce ayrılan bölgenin tamamı sıfırlanır (`.bss` ve
segmentler arası boşluklar için), sonra her segmentin dosyadaki içeriği
(`p_filesz` kadar) hedef adrese kopyalanır.

> **Neden doğrudan fiziksel adrese yazabiliyoruz?** UEFI, belleği **birebir eşlenmiş**
> (identity mapped) tutar: sanal adres = fiziksel adres. Yani C'de
> `(void *)0x100000` yazdığımızda gerçekten fiziksel 0x100000'a erişiriz.

## 2.4 boot_info: Bootloader ile kernel arasındaki sözleşme

`include/boot_info.h` projenin en önemli dosyalarından biridir. **Hem bootloader
hem kernel tarafından derlenir** ve ikisi arasındaki tek iletişim kanalıdır.

```c
struct boot_info {
    uint64_t magic;                 /* "BOOTINFO" */
    uint32_t version;
    uint32_t reserved0;

    struct framebuffer_info fb;     /* Ekran */

    uint64_t acpi_rsdp;             /* ACPI tablolarının kökü (PC) */
    uint64_t dtb;                   /* Device Tree (Raspberry Pi / ARM) */

    uint64_t kernel_phys_base;      /* Kernel nereye yüklendi */
    uint64_t kernel_phys_size;

    uint64_t mem_region_count;
    struct mem_region mem_map[];    /* Bellek haritası */
};
```

### Tasarım kararları

| Karar | Neden |
|---|---|
| **Kernel UEFI'yi bilmez** | İleride Raspberry Pi'de UEFI olmayabilir. Pi'nin bootloader'ı da aynı yapıyı doldurursa kernel hiç değişmeden çalışır. |
| **Yalnızca sabit genişlikli tipler, işaretçi yok** | Adresler `uint64_t` olarak tutulur. Böylece yapının bellekteki düzeni derleyiciden ve mimariden bağımsız kalır. |
| **Sihirli sayı (`magic`)** | `"BOOTINFO"` ASCII baytlarının 64-bit hâli. Kernel yanlış adrese atlanmışsa ilk kontrolde anlar. |
| **Sürüm numarası** | Yapı değişirse eski bootloader + yeni kernel uyumsuzluğu sessizce bozulmak yerine yakalanır. |
| **`mem_map[]` esnek dizi** | Bölge sayısı makineye göre değişir; yapı ile dizi tek bir bellek bloğunda durur. |

### Piksel formatı: renk maskeleri

UEFI piksel formatını bir enum ile söyler (`PixelBlueGreenRedReserved8BitPerColor`
vb.). Kernel'in bu UEFI'ye özgü enum'u bilmesini istemeyiz. Bunun yerine her renk
kanalının **kaç bit kaydırıldığını ve kaç bit olduğunu** veririz:

```
BGRX formatı, bellekte bayt sırası:  B  G  R  X
32-bit little-endian değer:          0x XX RR GG BB
                                         │  │  │  └─ blue_shift  = 0
                                         │  │  └──── green_shift = 8
                                         │  └─────── red_shift   = 16
                                         └────────── (kullanılmıyor)

piksel = (r << red_shift) | (g << green_shift) | (b << blue_shift)
```

Bu yöntem, kernel'e hangi formatla çalıştığını bilmeden **her** formatta doğru
renk üretme imkânı verir.

### Bellek haritasının sadeleştirilmesi

UEFI 15'ten fazla bellek tipi kullanır ve QEMU'da ~118 girdilik bir harita verir.
Kernel için bu kadar ayrıntı gereksizdir. Bootloader haritayı sade tiplere çevirir:

| UEFI tipi | Kernel tipi | Anlamı |
|---|---|---|
| `EfiConventionalMemory` | `MEM_USABLE` | Boş RAM |
| `EfiLoaderCode/Data`, `EfiBootServicesCode/Data` | `MEM_BOOTLOADER_RECLAIMABLE` | Şimdilik dokunma, sonra geri kazanılabilir |
| `0x80000000` (bizim tipimiz) | `MEM_KERNEL` | Kernel imajı |
| `EfiACPIReclaimMemory` | `MEM_ACPI_RECLAIMABLE` | ACPI tabloları |
| `EfiACPIMemoryNVS` | `MEM_ACPI_NVS` | Asla dokunma |
| `EfiMemoryMappedIO(PortSpace)` | `MEM_MMIO` | RAM değil, cihaz register'ları |
| `EfiUnusableMemory` | `MEM_BAD` | Bozuk RAM |
| Diğerleri (Runtime servisleri vb.) | `MEM_RESERVED` | Dokunma |

Ardından **aynı tipteki bitişik bölgeler birleştirilir**. QEMU'da 118 girdi böylece
36 bölgeye iner.

> **Önemli incelik — "Boot reclaimable":** `ExitBootServices`'ten sonra firmware'in
> Boot Services bellekleri teoride boşalır. Ama **firmware'in sayfa tabloları,
> GDT'si, IDT'si ve `boot_info`'nun kendisi** hâlâ bu bölgelerdedir ve biz hâlâ
> onları kullanıyoruz. Bu yüzden bu bölgeleri `MEM_USABLE` değil,
> `MEM_BOOTLOADER_RECLAIMABLE` olarak işaretledik. Kernel kendi sayfa tablolarını
> ve GDT/IDT'sini kurduktan (Aşama 5–6) sonra bunları geri kazanabilir.

## 2.5 ExitBootServices: Firmware'e veda

`ExitBootServices()` çağrısı UEFI'de geri dönüşü olmayan bir adımdır. Bundan
sonra:

- `Print`, `AllocatePool`, dosya okuma gibi **hiçbir Boot Service yoktur**,
- watchdog zamanlayıcısı kapanır,
- makinenin tek sahibi bizizdir.

Firmware bu çağrıyı kabul etmeden önce bir şartı kontrol eder: **elimizdeki bellek
haritası güncel mi?** Bunun için `GetMemoryMap()` her çağrıldığında bir
**`map_key`** (haritanın sürüm numarası) döner. Harita değişirse key de değişir.
`ExitBootServices(ImageHandle, map_key)` eski bir key ile çağrılırsa
`EFI_INVALID_PARAMETER` döner.

Burada bir tuzak var: **`Print` bile belleği değiştirebilir**, çünkü firmware
konsol işlerinde bellek ayırabilir. Bu yüzden şu kural kesindir:

```
GetMemoryMap()  ─┐
                 │   ◄── Burada Print YOK, bellek ayırma YOK!
                 │       Yalnızca saf hesaplama (harita dönüştürme) olabilir.
ExitBootServices(key) ─┘
```

Bootloader'daki döngü:

```c
for (int attempt = 0; ; attempt++) {
    status = get_memory_map(&mm);          /* Tampon yeterliyse bellek AYIRMAZ */
    ...
    if (!convert_memory_map(&mm, bi, region_capacity))   /* Saf hesaplama */
        ...
    status = uefi_call_wrapper(BS->ExitBootServices, 2, ImageHandle, mm.key);
    if (!EFI_ERROR(status))
        break;
    if (attempt >= 4)
        goto halt;
}
```

Bu döngüdeki üç ayrıntının her birinin bir nedeni var:

1. **Neden döngü?** Firmware arka planda (ör. bir zamanlayıcı olayında) bellek
   ayırmış olabilir. O zaman haritayı tekrar alıp yeniden deneriz.
2. **Neden `boot_info` önceden ayrıldı?** Dönüştürülmüş haritayı yazacağımız yer,
   döngüden **önce** ayrılmalıdır. Döngü içinde ayırmak haritayı yine değiştirirdi.
   Ayırma işleminin kendisi haritaya birkaç girdi ekleyebileceği için 32 girdilik
   yedek pay (`MEM_MAP_SPARE_ENTRIES`) bırakılır.
3. **Neden başarısızlıktan sonra mesaj yok?** UEFI spesifikasyonuna göre başarısız
   bir `ExitBootServices` denemesinden sonra yalnızca bellek servisleri
   (`GetMemoryMap`) çağrılabilir. `Print` bile yasaktır.

## 2.6 Kernel'e atlamak

```c
typedef void (__attribute__((sysv_abi)) *kernel_entry_t)(struct boot_info *);
...
((kernel_entry_t)(UINTN)kernel.entry)(bi);
```

Bir fonksiyon çağrısı, iki taraf **çağrı kuralında (ABI)** anlaştığında çalışır:
argümanlar hangi register'larda gider, hangi register'lar korunur. x86_64'te iki
yaygın kural vardır:

| ABI | Kullanan | 1. argüman | 2. argüman | 3. argüman |
|---|---|---|---|---|
| **System V** | Linux, bizim kernel | `RDI` | `RSI` | `RDX` |
| **Microsoft x64** | Windows, **UEFI** | `RCX` | `RDX` | `R8` |

Kernel'i System V ile çağırıyoruz, dolayısıyla `boot_info` adresi **`RDI`**
register'ında gider. Bunu `__attribute__((sysv_abi))` ile açıkça yazdık.

Kernel tarafında ilk çalışan kod `arch/x86_64/entry.asm`'dir. Aşama 2'deki ilk
hâli çok basitti: kesmeleri kapat, kendi yığınına geç, `kernel_main`'i çağır.
(Aşama 3'te genişletildi, bkz. [3.2](#32-cnin-çalışması-için-gereken-zemin).)

**Neden kendi yığınımız?** Atlama anında `RSP` hâlâ firmware'in yığınını gösterir.
O yığın "Boot reclaimable" bir bölgededir; kernel ileride orayı başka işe
kullanacağı için en baştan kendi yığınına geçer.

## 2.7 Hata hikâyesi: Kernel neden belleğe hiç kopyalanmadı?

Aşama 2'nin ilk denemesi başarısız oldu ve bu hatanın çözümü projenin en öğretici
anlarından biri oldu.

### Belirti

Seri port logu şöyle bitiyordu:

```
ExitBootServices cagriliyor, kernel'e geciliyor...
!!!! X64 Exception Type - 06(#UD - Invalid Opcode)  CPU Apic ID - 00000000 !!!!
RIP  - 00000000001012E0, ...
RDI  - 000000000E763018, ...
```

Bu satırlardan çıkan bilgi:

- `ExitBootServices` başarılı olmuş ve kernel'e atlanmış (`RIP` = `_start`'ın adresi).
- `RDI` geçerli bir `boot_info` adresi gösteriyor.
- Ama işlemci **ilk komutta** "bu geçerli bir komut değil" (`#UD`) diyor.

### Teşhis: Tahmin yerine ölçüm

`objdump` ile dosyaya baktığımızda o adreste geçerli kod (`cli`) vardı. Yani dosya
doğruydu, sorun bellekteydi. QEMU monitöründen çökme anındaki belleği okuduk:

```
(qemu) xp /16xb 0x1012e0
00000000001012e0: 0xff 0xff 0xff 0xff 0xff 0xff 0xff 0xff
```

Her bayt `0xFF` idi. `.bss` bölgesi bile `0xFF` doluydu, oysa o bölgeyi açıkça
sıfırlamıştık. Bootloader'a geçici teşhis satırları ekleyip ölçmeye devam ettik:

```
TESHIS yaz/oku 0x100000: 5A | kaynak[0x1000]: 8B 47 | ZeroMem sonrasi bss: FF
```

Bu satır sorunu daralttı:

- Hedefe **doğrudan** yazılan bayt (`5A`) yerinde duruyor, yani bellek çalışıyor.
- Kaynak tampon doğru (`8B 47`, dosyadakiyle aynı).
- Ama `ZeroMem` ve `CopyMem` ile yapılan yazmalar **hiç görünmüyor**.

Sorun gnu-efi'nin bu iki fonksiyonundaydı.

### Kök neden: ABI uyuşmazlığı

gnu-efi kütüphanesini (`libefi.a`) disassemble ettik:

```asm
<RtCopyMem>:
    test   %rcx,%rcx      ; hedef → RCX
    cmp    %rdx,%rcx      ; kaynak → RDX
    ...                   ; uzunluk → R8
```

`RtCopyMem` argümanlarını **Microsoft ABI**'siyle (`RCX`, `RDX`, `R8`) okuyordu.
Debian'ın paketlediği `libefi.a`, `EFIAPI` olarak işaretli fonksiyonları
`ms_abi` ile derlemiş. Bizim derlememiz ise `-DEFI_FUNCTION_WRAPPER` kullanıyordu.
Bu modda `EFIAPI` boş tanımlanır, yani biz bu fonksiyonları **System V** ile
(`RDI`, `RSI`, `RDX`) çağırıyorduk.

```
Biz gönderdik (System V):      CopyMem(hedef=RDI, kaynak=RSI, uzunluk=RDX)
Fonksiyon okudu (Microsoft):   CopyMem(hedef=RCX, kaynak=RDX, uzunluk=R8)
                                       ▲ çöp     ▲ aslında uzunluk!  ▲ çöp
```

Sonuçta `CopyMem` uzunluk değerini (ör. `0x12F7`) kaynak adresi sandı ve oradaki
alakasız belleği, `RCX`'te ne varsa oraya kopyaladı. Bu kopyalama `ZeroMem`'in
sıfırladığı alanı da ezdi.

**Aşama 1'de bu hata neden çıkmadı?** Çünkü Aşama 1'de `EFIAPI` işaretli bir
kütüphane fonksiyonunu hiç doğrudan çağırmamıştık.

### Çözüm

```make
BOOT_CFLAGS := ... -DGNU_EFI_USE_MS_ABI     # eskiden: -DEFI_FUNCTION_WRAPPER
```

Bu ayarla başlıklardaki `EFIAPI` = `__attribute__((ms_abi))` olur ve derleyici bu
fonksiyonları doğru kuralla çağırır. Bir şeye daha dikkat etmek gerekti: gnu-efi'nin
başlangıç kodu (`crt0` → `_entry`), bizim `efi_main`'imizi **System V** ile
çağırıyor. Bu yüzden `efi_main`'den `EFIAPI` kaldırıldı:

```c
EFI_STATUS efi_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
```

### Bu hatadan çıkan ders

> Hata görünce koda tahminle dokunmadık. Her adımda bir ölçüm yaptık
> (`objdump`, QEMU `xp`, teşhis satırları, disassembly) ve her ölçüm olası
> nedenlerin yarısını eledi. Kök neden, ilk belirtiden (#UD) çok uzaktaydı.

### Aşama 2'nin sonucu

```
=== Kernel basladi ===
boot_info    : 0x000000000E76F018
Kernel       : 0x00100000 - 0x00107000
--- Bellek haritasi (36 bolge) ---
  3  0x0000000000100000 - 0x0000000000107000      28 KiB  Kernel
 ...
Kernel: Asama 2 tamamlandi
```

Kernel firmware olmadan çalıştı, `boot_info`'yu okudu, seri porta yazdı ve
framebuffer'a kendi başına çizdi.

---

# Aşama 3 — Freestanding kernel ortamı

**Hedef:** Kernel'e düzgün bir C çalışma ortamı kurmak: libc olmadan kendi temel
kütüphanemiz, hata yönetimi ve ortak kod ile mimariye özel kodun net ayrımı.

## 3.1 Hosted ve freestanding

Normal bir C programı **hosted** ortamda çalışır: altında bir işletim sistemi ve
libc (glibc) vardır. `printf`, `malloc`, `memcpy` hep libc'den gelir ve libc de
işini işletim sistemine yaptırır.

Kernel ise işletim sisteminin **kendisidir**; altında kimse yoktur. Bu ortama
**freestanding** denir. C standardı, freestanding ortamda yalnızca libc'ye ihtiyaç
duymayan birkaç başlığı garanti eder:

| Başlık | İçerik |
|---|---|
| `<stdint.h>` | `uint8_t`, `uint64_t`, `UINT64_MAX`... |
| `<stddef.h>` | `size_t`, `NULL`, `offsetof` |
| `<stdarg.h>` | `va_list`, `va_arg` (değişken argümanlı fonksiyonlar için) |
| `<stdbool.h>` | `bool`, `true`, `false` |

Bu başlıklar gcc ile birlikte gelir ve libc'ye bağlı değildir.

### "libc yok" kuralını derleyiciye uygulatmak

`-ffreestanding` tek başına yetmez: `#include <string.h>` yazılırsa derleyici yine
sistemdeki glibc başlığını bulur. Bu yüzden şunu ekledik:

```make
KERNEL_CFLAGS := -nostdinc -isystem $(GCC_INCLUDE) -Iinclude -Ikernel/include ...
```

- `-nostdinc`: Sistem başlık klasörlerine (`/usr/include` = glibc) **hiç bakma**.
- `-isystem $(gcc -print-file-name=include)`: Yalnızca gcc'nin kendi freestanding
  başlıklarını kullan.
- `-Ikernel/include`: Kernel'in kendi başlıkları (`string.h`, `kprintf.h`...).

Artık kernel'e yanlışlıkla glibc girmesi **derleme hatası** oluyor:

```
$ echo '#include <stdio.h>' | gcc -nostdinc ... -c -
<stdin>:1:10: fatal error: stdio.h: No such file or directory
```

## 3.2 C'nin çalışması için gereken zemin

C kodu çalışmadan önce birinin şunları hazırlaması gerekir. Hosted bir programda
bunu `crt0` ve işletim sistemi yapar, bizde ise `entry.asm` yapıyor:

```nasm
_start:
    cli                         ; Kesmeleri kapat: henüz kendi IDT'miz yok
    cld                         ; Yön bayrağı = 0 (ABI bunu ister)

    mov r12, rdi                ; boot_info'yu sakla
    mov rdi, __bss_start        ; .bss'i sıfırla
    mov rcx, __bss_end
    sub rcx, rdi
    shr rcx, 3                  ; 8 baytlık kelime sayısı
    xor eax, eax
    rep stosq                   ; RCX kez [RDI] = 0, RDI += 8
    mov rdi, r12                ; boot_info → kernel_main'in 1. argümanı

    mov rsp, stack_top          ; Kendi 16 KiB yığınımız
    xor rbp, rbp                ; GDB backtrace burada dursun
    call kernel_main
```

| Adım | Neden gerekli |
|---|---|
| `cli` | Kesme gelirse işlemci IDT'ye bakar; ama IDT hâlâ firmware'in. Aşama 5'e kadar kesmeler kapalı. |
| `cld` | System V ABI, fonksiyon girişinde yön bayrağının 0 olmasını şart koşar. Firmware'e güvenmiyoruz. |
| **`.bss`'i sıfırla** | C, ilk değeri verilmemiş global değişkenlerin 0 olduğunu varsayar. |
| Kendi yığını | Firmware'in yığını geri kazanılacak bellekte. |

**Bootloader zaten `.bss`'i sıfırlıyordu, neden tekrar?** Çünkü kernel, kendisini
kimin yüklediğine güvenmemeli. Raspberry Pi'de `kernel8.img`'yi yükleyen firmware
`.bss`'in varlığından bile haberdar değildir. Kendi C ortamını kuran kernel, her
bootloader ile çalışır.

`.bss`'in sınırları linker script'te işaretlenir:

```ld
.bss : {
    . = ALIGN(8);
    __bss_start = .;
    *(COMMON) *(.bss .bss.*)
    . = ALIGN(8);
    __bss_end = .;
} :data
```

Bu semboller C'den de görünür. Değerleri yoktur, yalnızca **adresleri** anlamlıdır:

```c
extern char __kernel_start[], __kernel_end[];
kprintf("Kernel: 0x%08llx - 0x%08llx\n", (uintptr_t)__kernel_start, ...);
```

## 3.3 Kendi string kütüphanemiz

`kernel/lib/string.c`: `memset`, `memcpy`, `memmove`, `memcmp`, `strlen`,
`strnlen`, `strcmp`, `strncmp`, `strlcpy`.

### Neden `memset` olmadan kernel derlenmez?

Kodda hiç `memset` çağırmasak bile **gcc kendiliğinden memset çağrısı üretebilir**.
Örneğin büyük bir struct'ı sıfırlamak ya da bir diziyi döngüyle doldurmak gcc
tarafından `memset` çağrısına dönüştürülebilir. gcc'nin freestanding modu bile
`memset`, `memcpy`, `memmove` ve `memcmp`'in var olduğunu varsayar.

### Sonsuz özyineleme tuzağı

```c
void *memset(void *dst, int c, size_t n)
{
    uint8_t *d = dst;
    while (n--)
        *d++ = (uint8_t)c;      /* gcc: "Bu bir memset döngüsü!" → memset(...) */
    return dst;
}
```

gcc bu döngüyü tanıyıp `memset` çağrısına çevirirse `memset` kendini sonsuza dek
çağırır. Bunu engellemek için `-fno-tree-loop-distribute-patterns` kullanıyoruz.

### Diğer incelikler

- **`memmove`:** Kaynak ve hedef çakışabilir. Hedef kaynağın ilerisindeyse
  kopyalama **sondan başa** yapılmalıdır, yoksa kaynak okunmadan ezilir.
- **`strcmp`:** Karşılaştırma `unsigned char` üzerinden yapılır. Aksi hâlde
  `0x80` üstündeki baytlar (ör. Türkçe harflerin UTF-8 baytları) negatif sayılır
  ve sıralama bozulur.
- **`strlcpy`:** `strcpy` taşmaya açıktır. `strlcpy` hedefi her zaman sonlandırır
  ve kaynağın uzunluğunu döner; dönüş değeri `>= size` ise metin kesilmiş demektir.

## 3.4 kprintf: printf'i sıfırdan yazmak

### Mimari: Bir çekirdek, iki çıkış

```
                      ┌──────────────────────────┐
  kprintf(fmt, ...) ─►│                          │──► out_console() ──► console_putc()
                      │  format(out, ctx, fmt)   │
ksnprintf(buf, ...) ─►│  (tüm format mantığı)    │──► out_buffer()  ──► buf[pos++]
                      └──────────────────────────┘
```

Tüm format işini tek bir `format()` fonksiyonu yapar ve ürettiği her karakteri bir
**çıkış fonksiyonuna** verir. `kprintf` bu çıkışı konsola, `ksnprintf` bir tampona
bağlar. Böylece format kodu tek bir yerde durur ve iki taraf da aynı şekilde test
edilmiş olur.

### Bir format belirtecinin anatomisi

```
 %  -0#   12   .5    ll    x
 │   │    │    │     │     └─ dönüşüm  : d i u x X o c s p %
 │   │    │    │     └─────── uzunluk  : hh h l ll z
 │   │    │    └───────────── hassasiyet: sayıda en az basamak, metinde en çok karakter
 │   │    └────────────────── genişlik  : en az bu kadar karakter (ya da * ile argümandan)
 │   └─────────────────────── bayraklar : - sola yasla · 0 sıfırla doldur · # 0x öneki
 └─────────────────────────── başlangıç
```

### Bir sayı nasıl yazılır?

`put_number()` çıktıyı şu düzende üretir:

```
[sol boşluklar] [işaret/önek] [sıfırlar] [basamaklar] [sağ boşluklar]

   "%8d",   -42  →   "     -42"
   "%08d",  -42  →   "-0000042"      ← '0' bayrağı: sıfırlar önekten SONRA
   "%-8d|", -42  →   "-42     |"
   "%#06x", 255  →   "0x00ff"
   "%.3d",    7  →   "007"           ← hassasiyet: en az 3 basamak
```

Basamaklar **tersten** üretilir (`değer % taban` en düşük basamağı verir), sonra
ters sırayla yazılır.

**Küçük bir tuzak:** `INT64_MIN`'in mutlak değeri `int64_t`'ye sığmaz
(`-(-9223372036854775808)` taşar). Bu yüzden mutlak değer işaretsiz aritmetikle
alınır:

```c
uint64_t mag = v < 0 ? (uint64_t)0 - (uint64_t)v : (uint64_t)v;
```

### Derleyici bizim için kontrol ediyor

```c
int kprintf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
```

Bu öznitelik sayesinde gcc, standart `printf`'teki gibi format ile argüman tipi
uyuşmazlıklarını derleme anında yakalar. Örneğin `kprintf("%d", (uint64_t)x)`
yazılırsa uyarı verir.

## 3.5 panic ve kassert

Kernel'de "olmaması gereken" bir durumla karşılaşınca sessizce devam etmek,
hatanın çok uzakta ve anlaşılmaz biçimde patlamasına yol açar. Bunun yerine
**yüksek sesle ve hemen durmak** gerekir:

```c
#define panic(...) panic_at(__FILE__, __LINE__, __VA_ARGS__)

#define kassert(expr)                                  \
    do {                                               \
        if (!(expr))                                   \
            panic("kassert basarisiz: %s", #expr);     \
    } while (0)
```

- `__FILE__` ve `__LINE__` hatanın yerini, `#expr` de koşulun metnini verir.
- `do { } while (0)`, makronun `if/else` içinde tek bir ifade gibi davranmasını
  sağlar.

Çıktı şöyle görünür:

```
*** KERNEL PANIC (kernel/main.c:126) ***
kassert basarisiz: bi->mem_region_count == 0
Sistem durduruldu.
```

`panic_at` içinde bir **yeniden giriş kilidi** var: panic sırasında yine panic olursa
(ör. `kprintf`'in kendisi bozuksa) sonsuz döngüye girmek yerine doğrudan durur.

## 3.6 Ortak kod ve mimari kodu ayrımı

Projenin taşınabilirlik kuralı: **Ortak kernel kodu donanıma hiç dokunmaz.**
`asm`, port I/O ve özel register erişimi yalnızca `arch/<mimari>/` altında olabilir.

```
            kernel/ (mimariden bağımsız)
   ┌──────────────────────────────────────────────┐
   │ main.c  console.c  panic.c  fb.c  fbcon.c    │
   │ lib/kprintf.c  lib/string.c  lib/utf8.c      │
   └──────────────────────┬───────────────────────┘
                          │  yalnızca bu arayüz:
                          ▼
            kernel/include/arch.h
   ┌──────────────────────────────────────────────┐
   │ void arch_early_init(void);                  │
   │ void arch_serial_putc(char c);               │
   │ _Noreturn void arch_halt(void);              │
   └──────────┬──────────────────────┬────────────┘
              ▼                      ▼
     arch/x86_64/              arch/aarch64/  (ileride)
     ├─ entry.asm              ├─ entry.S
     ├─ cpu.c                  ├─ ...
     ├─ serial.c  (COM1)       ├─ uart.c  (PL011)
     ├─ x86_64.h  (inb/outb)   └─ config.mk
     ├─ linker.ld
     └─ config.mk
```

- **`arch.h`** ortak arayüzdür. Yeni bir mimari eklemek, bu fonksiyonları o mimari
  için yazmak demektir.
- **`x86_64.h`** mimarinin **iç** başlığıdır (`inb`/`outb`). Ortak kod onu include
  etmez.
- **`config.mk`** mimariye özel derleme ayarlarını tutar: derleyici bayrakları
  (`-mno-red-zone`, `-mgeneral-regs-only`), assembler (NASM), EFI dosya adı
  (`BOOTX64.EFI`). Ana Makefile `make ARCH=...` ile doğru dosyayı include eder.

### Bazı x86_64 bayrakları neden var?

| Bayrak | Neden |
|---|---|
| `-mno-red-zone` | System V ABI, fonksiyonların yığın işaretçisinin **altındaki** 128 baytı izinsiz kullanmasına izin verir ("red zone"). Kernel'de bir kesme tam o anda gelirse işlemci o alanın üzerine yazar. |
| `-mgeneral-regs-only` | gcc'nin SSE/FPU register'larını kullanmasını engeller; böylece kesme anında bu büyük register'ları kaydetmemiz gerekmez. |
| `-fno-pie -fno-pic` | Kernel sabit adrese bağlanır. Ubuntu'nun gcc'si varsayılan olarak konumdan bağımsız kod üretir. |
| `-fcf-protection=none` | Ubuntu'nun her fonksiyona eklediği `endbr64` (CET) komutlarını kapatır. |

### Konsol katmanı

`kprintf` çıktıyı doğrudan seri porta değil, **`console_putc`**'a verir. Konsol
da çıktıyı hedeflere dağıtır. Aşama 3'te tek hedef seri porttu; Aşama 4'te ekran
eklendiğinde `kprintf` kullanan hiçbir satırın değişmesi gerekmedi.

## 3.7 Kendini sınayan kernel

libc olmadığı için string ve printf fonksiyonlarını kendimiz yazdık. Bozuk bir
`kprintf`, ileride her debug çıktısını yanıltıcı yapar. Bu yüzden kernel her
açılışta kendi kütüphanesini sınar (`kernel/selftest.c`):

```c
CHECK_FMT("-0042", "%05d", -42);
CHECK_FMT("0x00ff", "%#06x", 255u);
CHECK_FMT("-9223372036854775808", "%lld", (long long)INT64_MIN);
...
memmove(buf + 2, buf, 5);   /* Çakışan bölgeler */
check(strcmp(buf, "0101234789") == 0, ...);
```

Testlerden biri bile başarısız olursa kernel `panic` ile durur.

### Testi de test etmek

Bir test yalnızca beklentisi doğruysa işe yarar. Hem kodu hem beklentiyi aynı
kişi yazınca ikisi aynı yönde yanlış olabilir. Bu yüzden aynı test satırlarını
**host'taki glibc `snprintf`** ile derleyip çalıştırdık:

```
glibc ile karsilastirma: 35/35 ayni
```

Ayrıca `panic` yolunu da geçici bir yanlış `kassert` ile sınadık ve çıktının
dosya/satır bilgisiyle geldiğini gördük.

### Aşama 3'ün sonucu

```
=== Kernel basladi ===
selftest: 57/57 basarili
boot_info    : 0x000000000e763018
Kernel       : 0x00100000 - 0x00109000 (bss 0x00104000 - 0x00108060)
...
Kernel: Asama 3 tamamlandi
```

---

# Aşama 4 — Framebuffer metin konsolu

**Hedef:** Kernel ekrana, seri porttaki gibi rahatça yazı yazabilsin. Türkçe
karakterler, renkler ve satır kaydırma da desteklensin.

Framebuffer yalnızca bir **piksel dizisidir**. "Harf" diye bir kavram bilmez. Ekrana
"A" yazmak, doğru piksellere doğru renkleri koymak demektir. Bunun için dört parça
gerekiyor:

```
"Aşama"  ──UTF-8 çözücü──►  A, ş, a, m, a   (kod noktaları)
                                  │
                       ──font──►  glif numaraları → bit haritaları
                                  │
                       ──fbcon──► hangi hücreye, hangi renkle
                                  │
                       ──fb.c───► piksellere yaz
```

## 4.1 Bir harf aslında nedir? PSF fontları

Linux konsolunun kullandığı **PSF (PC Screen Font)** formatını seçtik. PSF bir
**bitmap** fonttur: her harf (glif) sabit boyutlu bir bit haritasıdır. Her bit bir
pikseldir (1 = yazı rengi, 0 = zemin) ve en soldaki piksel en yüksek bittir.

Kullandığımız fonttaki (`Lat15-Terminus16`, 8x16 piksel) iki glifin bellekteki
gerçek hâli:

```
 'A'  (U+0041, glif 65)           'ş'  (U+015F, glif 210)
 satır  bayt  piksel              satır  bayt  piksel
  0     0x00  ........             0     0x00  ........
  1     0x00  ........             1     0x00  ........
  2     0x3C  ..████..             2     0x00  ........
  3     0x42  .█....█.             3     0x00  ........
  4     0x42  .█....█.             4     0x00  ........
  5     0x42  .█....█.             5     0x3E  ..█████.
  6     0x42  .█....█.             6     0x40  .█......
  7     0x7E  .██████.             7     0x40  .█......
  8     0x42  .█....█.             8     0x3C  ..████..
  9     0x42  .█....█.             9     0x02  ......█.
 10     0x42  .█....█.            10     0x02  ......█.
 11     0x42  .█....█.            11     0x7C  .█████..
 12     0x00  ........            12     0x10  ...█....   ← çengel
 13     0x00  ........            13     0x10  ...█....
 14     0x00  ........            14     0x20  ..█.....
 15     0x00  ........            15     0x00  ........
```

Yani bütün bir harf yalnızca **16 bayttır**. 256 glifli font 4 KiB tutar.

### PSF1 ve PSF2

| | PSF1 | PSF2 |
|---|---|---|
| Sihirli baytlar | `36 04` | `72 B5 4A 86` |
| Başlık | 4 bayt | 32 bayt |
| Glif genişliği | Her zaman 8 | Herhangi biri (ör. 10, 12, 16) |
| Glif sayısı | 256 ya da 512 | Herhangi biri |
| Unicode tablosu | UTF-16 değerler, `0xFFFF` ayraç | UTF-8 baytlar, `0xFF` ayraç |

İkisini de destekliyoruz (`kernel/font.c`).

### Neden bu font?

Sistemdeki fontları tarayıp Türkçe harfleri aradık:

```
Lat15-Terminus16  glif 256  eksik: yok      ← seçtiğimiz
Lat2-Terminus16   glif 256  eksik: ğĞıİ     ← Türkçe için uygun değil!
Uni2-Terminus16   glif 512  eksik: yok
```

Lat2 ("Orta Avrupa") fontunda **ğ, Ğ, ı, İ yok**. Türkçe "Latin-5" kümesindedir;
`Lat15` (Latin-1 + Latin-5) bunları içerir. Terminus fontu SIL Open Font License
ile lisanslıdır.

## 4.2 Fontu kernel'e gömmek

Henüz dosya sistemimiz yok, yani font dosyasını açıp okuyamayız. Çözüm: fontu
**derleme anında kernel imajının içine** koymak.

```c
/* kernel/font_data.c */
__asm__(
    ".section .rodata\n"
    ".balign 16\n"
    ".global font_psf_start\n"
    "font_psf_start:\n"
    ".incbin \"" FONT_FILE "\"\n"      /* dosyanın baytlarını olduğu gibi koy */
    ".global font_psf_end\n"
    "font_psf_end:\n"
    ".previous\n");
```

GNU as'in `.incbin` direktifi bir dosyanın baytlarını olduğu gibi `.rodata`'ya
koyar. Başa ve sona konan etiketler C'den dizinin sınırları olarak görünür:

```c
extern const uint8_t font_psf_start[], font_psf_end[];
font_load(font_psf_start, font_psf_end - font_psf_start);
```

Bu yöntem hem x86_64'te hem aarch64'te çalışır, çünkü ikisi de GNU as kullanır.

### Makefile tarafı

```make
FONT_SRC ?= /usr/share/consolefonts/Lat15-Terminus16.psf.gz

$(FONT_PSF): $(FONT_SRC) $(BUILD_DIR)/font.src
	gzip -dc $< > $@

$(FONT_OBJ): $(FONT_PSF)                                  # font değişince yeniden derle
$(FONT_OBJ): KERNEL_CFLAGS += -DFONT_FILE='"$(FONT_PSF)"'
```

- Font sistemden alınır ve **depoya kopyalanmaz**.
- `.incbin` ile gömülen dosyayı derleyicinin bağımlılık takibi (`-MMD`) bilmez. Bu
  yüzden `font_data.o`'nun font dosyasına bağımlılığı Makefile'da elle yazılır.
- `font.src` küçük bir "damga" dosyasıdır: `make FONT_SRC=...` ile font
  değiştirildiğinde yeniden açma işlemini tetikler.

## 4.3 Karakterden glife: Unicode tablosu

Fontta 256 glif var, ama Unicode'da 1 milyondan fazla kod noktası var. "ş harfi
(U+015F) kaçıncı glif?" sorusunun cevabı fontun sonundaki **Unicode tablosunda**
durur:

```
glif 0:   U+00A9 [ayraç]
glif 1:   ...    [ayraç]
...
glif 65:  U+0041 [ayraç]                   ← 'A'
...
glif 210: U+015F [ayraç]                   ← 'ş'
```

Bazı glifler birden fazla karakteri gösterebilir. Örneğin Latin 'A' ile Kiril 'А'
aynı görünür ve aynı glifi paylaşabilir.

### Arama tablosu

Font yüklenirken tablo **kod noktasına göre sıralı** bir diziye dönüştürülür ve
sonra **ikili arama** (binary search) ile aranır:

```c
static struct map_entry { uint32_t cp; uint32_t glyph; } map[FONT_MAP_MAX];
```

Henüz bellek ayırıcımız (heap) olmadığı için dizi statiktir (2048 girdi; en büyük
fontumuzda ~800 girdi var). 528 girdide ikili arama en fazla 10 adımda sonuç verir.

### Fontta olmayan karakterler

Fontta olmayan bir karakter (ör. 😀) yazılırsa **yedek glif** kullanılır: önce
`U+FFFD` (`�`) aranır, o da yoksa `?`. Kullandığımız font U+FFFD'yi `◆` glifine
eşlediği için ekranda `◆` görünür.

## 4.4 UTF-8 çözücü

Kaynak dosyalarımız UTF-8'dir. `kprintf("Türkçe")` yazdığımızda bellekteki baytlar
şunlardır:

```
 T    ü        r    k    ç        e
 54   C3 BC    72   6B   C3 A7    65
```

Yani `ü` **iki bayttır**. UTF-8'in kuralları:

| Bayt deseni | Uzunluk | Aralık | Örnek |
|---|---|---|---|
| `0xxxxxxx` | 1 | U+0000–U+007F | `A` = `41` |
| `110xxxxx 10xxxxxx` | 2 | U+0080–U+07FF | `ş` = `C5 9F` |
| `1110xxxx 10xxxxxx 10xxxxxx` | 3 | U+0800–U+FFFF | `€` = `E2 82 AC` |
| `11110xxx 10xxxxxx ×3` | 4 | U+10000–U+10FFFF | `😀` = `F0 9F 98 80` |

Örneğin `ş` = `C5 9F`:

```
C5 = 110 00101  → ilk bayt, 1 devam baytı gelecek, veri: 00101
9F = 10 011111  → devam baytı,                      veri: 011111
                  birleşim: 00101 011111 = 0x15F = U+015F = ş
```

### Bayt bayt çalışan çözücü

Konsol karakterleri **tek tek** alır (`console_putc(char)`), yani bir harfin
baytları ayrı çağrılarla gelir. Bu yüzden çözücü yarım kalan karakteri hatırlayan
bir durum makinesidir (`struct utf8_decoder`).

### Geçersiz girdiye karşı dayanıklılık

| Durum | Örnek | Sonuç |
|---|---|---|
| Tek başına devam baytı | `80` | `U+FFFD` |
| **Overlong** (gereğinden uzun kodlama) | `C0 80` (= 0, ama 1 bayt yeterdi) | `U+FFFD` |
| UTF-16 vekil aralığı | `ED A0 80` (U+D800) | `U+FFFD` |
| Yarım dizi + yeni karakter | `C5 41` | `U+FFFD`, sonra `A` |

Son satır önemli: yarım bir dizinin ardından gelen `A` harfi **kaybolmaz**. Bu
yüzden `utf8_feed` tek çağrıda iki kod noktası dönebilir.

> Overlong kontrolü güvenlik açısından önemlidir. Bir sistem `C0 AF`'yi `/` olarak
> kabul ederse, "`/` karakteri var mı?" diye bayt bayt bakan bir filtre atlatılabilir.

## 4.5 Glifi ekrana çizmek

`fb_blit_mono()`, 1 bit/piksel bir bit haritasını iki renkle framebuffer'a çizer:

```c
for (uint32_t row = 0; row < vis_h; row++) {
    const uint8_t *bits = bitmap + row * stride;
    volatile uint32_t *line = (volatile uint32_t *)(fb.base + (y + row) * fb.pitch) + x;
    for (uint32_t col = 0; col < vis_w; col++) {
        bool on = bits[col >> 3] & (0x80 >> (col & 7));
        line[col] = on ? fg : bg;
    }
}
```

`bits[col >> 3] & (0x80 >> (col & 7))` ifadesi, satırdaki `col`. pikselin bitini
okur:

- `col >> 3` = `col / 8`: hangi bayt,
- `col & 7` = `col % 8`: o bayttaki kaçıncı bit (soldan, `0x80` en soldaki).

10 piksel genişliğindeki bir fontta her satır 2 bayttır; bu formül o durumu da
kendiliğinden doğru işler.

**`pitch` neden genişlikle aynı değil?** Framebuffer'da bir satırın bellekteki
uzunluğu (pitch), donanım hizalaması nedeniyle görünen genişlikten büyük olabilir.
`y`. satırın adresi her zaman `taban + y × pitch`'tir, `taban + y × genişlik × 4`
değil.

**`volatile` neden?** Framebuffer cihaz belleğidir. `volatile`, derleyicinin bu
yazmaları "gereksiz" bulup atlamasını ya da birleştirmesini engeller.

## 4.6 Metin konsolu: fbcon

`fbcon`, ekranı bir **hücre ızgarası** olarak görür:

```
1280 × 800 piksel ekran  /  8 × 16 piksel font  =  160 sütun × 50 satır
```

### Hücre tablosu

Ekrandaki her hücrenin ne gösterdiği bellekte de tutulur:

```c
struct cell {
    uint16_t glyph;     /* Hangi glif */
    uint8_t fg, bg;     /* Yazı ve zemin rengi (palet indeksi) */
};
static struct cell cells[MAX_ROWS][MAX_COLS];
```

Bu tablo iki şeyi mümkün kılar:

**1. Değişmeyen hücreyi çizmemek:**

```c
static void set_cell(uint32_t r, uint32_t c, struct cell ce)
{
    if (cell_equal(&cells[r][c], &ce))
        return;                 /* Ekranda zaten bu var */
    cells[r][c] = ce;
    draw_cell(r, c);
}
```

**2. Hızlı kaydırma:** Ekran dolduğunda her satır bir yukarı kayar. Bunun iki yolu
var:

| Yöntem | Maliyet |
|---|---|
| Framebuffer'ı okuyup bir satır yukarı kopyalamak | Her kaydırmada ~4 MB **cihaz belleğinden okuma** + yazma. Cihaz belleğinden okuma yavaştır. |
| **Hücre tablosunu kaydırıp yalnızca değişen hücreleri çizmek** | Yalnızca RAM'de karşılaştırma. Satırların büyük kısmı boşluk olduğu için çok az çizim. |

İkinci yolu seçtik:

```c
static void scroll_up(void)
{
    for (uint32_t r = 0; r + 1 < rows; r++)
        for (uint32_t c = 0; c < cols; c++)
            set_cell(r, c, cells[r + 1][c]);   /* Aynıysa çizilmez */
    for (uint32_t c = 0; c < cols; c++)
        set_cell(rows - 1, c, blank_cell());
}
```

### Kontrol karakterleri

| Karakter | Etki |
|---|---|
| `\n` | Alt satırın başına geç; son satırdaysa ekranı kaydır |
| `\r` | Satır başına dön |
| `\t` | Bir sonraki 8'in katı sütuna kadar boşluk |
| `\b` | Bir sütun geri |
| Satır sonu | Otomatik olarak alt satıra geç |

## 4.7 Renkler: ANSI escape kodları

Renkleri kendi API'mizle değil, **terminallerin zaten anladığı standart ANSI
kodlarıyla** destekledik:

```c
kprintf("\033[1m\033[36m" "UEFI OS" "\033[0m");   /* parlak cyan */
kprintf(ANSI_BOLD ANSI_CYAN "UEFI OS" ANSI_RESET); /* aynısı, makrolarla */
```

Bu seçimin büyük bir avantajı var: Aynı baytlar seri porta da gider ve **seri
terminal de aynı renkleri gösterir**. Tek bir `kprintf` iki çıkışta da renkli
görünür.

### Ayrıştırıcı: küçük bir durum makinesi

```
              ESC (0x1B)                '['
  ┌────────┐ ──────────► ┌─────┐ ──────────────► ┌─────┐
  │ NORMAL │             │ ESC │                 │ CSI │ ◄─┐ rakam: parametre biriktir
  └────────┘ ◄────────── └─────┘                 └─────┘ ──┘ ';'  : yeni parametre
      ▲        başka bayt                           │
      │                                             │ 0x40-0x7E (komut harfi)
      └─────────────────────────────────────────────┘ 'm' ise renkleri uygula
```

`"\033[1;31m"` girdisi şöyle işlenir: `ESC` → `[` → `1` → `;` → `3` → `1` → `m`.
Parametreler `{1, 31}` olur: parlak + kırmızı.

### Desteklenen SGR kodları

| Kod | Anlamı |
|---|---|
| `0` | Sıfırla |
| `1` / `22` | Parlak aç / kapat |
| `30–37` / `90–97` | Yazı rengi (normal / parlak) |
| `40–47` / `100–107` | Zemin rengi (normal / parlak) |
| `39` / `49` | Varsayılan yazı / zemin rengi |

Palet 16 standart VGA rengi ile konsolun iki varsayılan rengini (açık gri yazı,
lacivert zemin) içerir. Renkler başlangıçta bir kez framebuffer'ın piksel formatına
çevrilir (`fb_rgb`).

## 4.8 Doğrulama

### Otomatik testler

`selftest` 57'den 85 teste çıktı:

- UTF-8: 1-4 baytlık karakterler, overlong, vekil, yarım dizi
- Font: `A`, boşluk ve on iki Türkçe harfin (çÇğĞıİöÖşŞüÜ) fontta olması, olmayan
  karakterin yedek glife düşmesi

### Görsel doğrulama

`make test` QEMU'yu ekransız çalıştırır, seri logda beklenen satırı arar ve
ekranın görüntüsünü alır (`build/x86_64/screen.png`). Bellek haritası ekrana
sığmayacak kadar uzun olduğu için **her testte kaydırma da sınanmış olur**.

### İkinci bir fontla sınama

Varsayılan font PSF1 formatında. PSF2 kodunu da sınamak için 10x20 piksellik bir
PSF2 fontla derledik:

```
make FONT_SRC=/usr/share/consolefonts/Lat15-Terminus20x10.psf.gz
→ Konsol: 128x40 karakter, font 10x20 piksel
```

10 piksel genişlik, glif satırlarının 2 bayt olduğu kod yolunu da sınadı.

### Göze değil, ölçüme güvenmek

Ekran görüntüsünde bazı harfler beyaz, bazıları renkli **görünüyordu**. Kodu
değiştirmeden önce PNG'yi çözüp her hücredeki piksel renklerini saydık:

```
satir0 U [('#102040', 171), ('#55ffff', 29)]
satir0 E [('#102040', 171), ('#55ffff', 29)]
satir0 I [('#102040', 183), ('#55ffff', 17)]
```

Her harf tam olarak `#55ffff` (parlak cyan) renkteydi. Hata yoktu; açık renkler
küçük ölçekte beyaza benziyordu. **Ölçmeden kodu "düzeltseydik", çalışan kodu
bozacaktık.**

### Aşama 4'ün sonucu

Ekranda:

```
UEFI OS - x86_64 - Aşama 4: Framebuffer metin konsolu
Konsol: 160x50 karakter, font 8x16 piksel
Türkçe: çÇ ğĞ ıİ öÖ şŞ üÜ  -  "Pijamalı hasta yağız şoföre çabucak güvendi."
Kutu  : ┌──────┐ │ OK │ └──────┘   Yedek glif: ◆
Renkler:  0  1  2  3  4  5  6  7
          8  9  10  11  12  13  14  15

selftest: 85/85 basarili
...
Kernel: Asama 4 tamamlandi
```

---

## Derleme ve çalıştırma

```sh
make              # bootloader + kernel derle → build/x86_64/esp/
make run          # QEMU'yu pencereli çalıştır (seri çıktı terminale)
make test         # ekransız çalıştır, seri logu kontrol et, ekran görüntüsü al
make clean        # build/ klasörünü sil

make FONT_SRC=/usr/share/consolefonts/Uni2-Terminus16.psf.gz   # başka font
```

Test çıktıları:

| Dosya | İçerik |
|---|---|
| `build/x86_64/serial.log` | Firmware, bootloader ve kernel'in tüm seri çıktısı |
| `build/x86_64/screen.png` | Test sonunda ekranın görüntüsü |
| `build/x86_64/kernel.elf` | Debug bilgili kernel (GDB ile kullanılabilir) |

Faydalı inceleme komutları:

```sh
readelf -l build/x86_64/kernel.elf      # segmentler
nm -n build/x86_64/kernel.elf           # semboller, adrese göre
nm -u build/x86_64/kernel.elf           # çözülmemiş semboller (boş olmalı)
objdump -d build/x86_64/kernel.elf      # disassembly
```

---

## Dosya haritası

```
uefi-os/
├── boot/uefi/
│   ├── main.c            Bootloader: kernel yükleme, boot_info, ExitBootServices
│   └── elf.h             Gereken kadar ELF64 tanımı
├── include/
│   └── boot_info.h       Bootloader ↔ kernel sözleşmesi
├── kernel/                                          (mimariden bağımsız)
│   ├── main.c            kernel_main: başlatma sırası
│   ├── console.c         Çıktıyı seri port + ekrana dağıtır
│   ├── panic.c           panic(), kassert()
│   ├── fb.c              Framebuffer: dikdörtgen, glif çizimi
│   ├── font.c            PSF1/PSF2 ayrıştırıcı, Unicode → glif
│   ├── font_data.c       Fontu .incbin ile kernel'e gömer
│   ├── fbcon.c           Metin konsolu: ızgara, kaydırma, ANSI renkleri
│   ├── selftest.c        Açılış testleri (85 test)
│   ├── lib/
│   │   ├── string.c      memset, memcpy, strcmp, strlcpy ...
│   │   ├── kprintf.c     kprintf, ksnprintf
│   │   └── utf8.c        UTF-8 çözücü
│   └── include/          Kernel başlıkları (arch.h = mimari arayüzü)
├── arch/x86_64/                                     (x86_64'e özel)
│   ├── entry.asm         _start: cli, cld, .bss, yığın → kernel_main
│   ├── linker.ld         0x100000 yerleşimi, segmentler, .bss sınırları
│   ├── cpu.c             arch_early_init, arch_halt
│   ├── serial.c          COM1 (16550 UART)
│   ├── x86_64.h          İç başlık: inb/outb
│   └── config.mk         Derleme ayarları
├── Makefile
└── run.sh                QEMU başlatıcı ve test betiği
```

---

## Öğrendiklerimiz

1. **Sözleşmeler ayrı tutulmalı.** `boot_info` sayesinde kernel UEFI'yi hiç
   bilmiyor. Raspberry Pi'ye geçişte kernel'in büyük kısmı değişmeden kalacak.

2. **ABI görünmez ama her yerdedir.** İki taraf argümanların hangi register'da
   gideceği konusunda anlaşmazsa derleyici uyarmaz, kod derlenir ve sessizce yanlış
   çalışır. Aşama 2'deki en zor hata buydu.

3. **Firmware ile çalışırken sıralama önemlidir.** `GetMemoryMap` ile
   `ExitBootServices` arasında tek bir `Print` bile işleri bozabilir.

4. **Kurallar mümkünse derleyiciye uygulatılmalı.** "Kernel'de libc yok" kuralını
   akılda tutmak yerine `-nostdinc` ile derleme hatasına çevirdik; `kprintf`'e
   `format(printf)` özniteliği ekleyerek tip hatalarını derleyiciye yakalattık.

5. **Kernel kimseye güvenmemeli.** Bootloader `.bss`'i sıfırlıyor olsa bile kernel
   bunu kendisi yapıyor; firmware COM1'i ayarlamış olsa bile kernel yeniden ayarlıyor.

6. **Testin beklentisi de test edilmeli.** Beklenen değerleri glibc ile
   karşılaştırmak, "kod ve test aynı yönde yanlış" ihtimalini eledi.

7. **Tahmin değil, ölçüm.** `#UD` hatasında da renk şüphesinde de cevap ölçümden
   geldi: QEMU monitörü, disassembly, PNG piksel sayımı.

---

## Küçük sözlük

| Terim | Açıklama |
|---|---|
| **ABI** | Application Binary Interface. Fonksiyonların derlenmiş kodda nasıl çağrılacağının kuralları: argümanların hangi register'larda gideceği gibi. |
| **ACPI / RSDP** | PC donanımını tarif eden tablolar / bu tabloların kök işaretçisi. |
| **.bss** | İlk değeri verilmemiş global değişkenlerin bölümü. Dosyada yer kaplamaz, bellekte sıfırlanır. |
| **Boot Services** | UEFI'nin yalnızca `ExitBootServices`'e kadar var olan servisleri (bellek, dosya, konsol...). |
| **DTB** | Device Tree Blob. ARM sistemlerinde donanımı tarif eden yapı (PC'deki ACPI'nin karşılığı). |
| **ELF** | Linux'un çalıştırılabilir dosya formatı. |
| **ESP** | EFI System Partition. Firmware'in önyükleme dosyalarını aradığı FAT bölümü. |
| **Framebuffer** | Ekranın piksellerini tutan bellek bölgesi. Buraya yazılan doğrudan ekranda görünür. |
| **Freestanding** | Altında işletim sistemi ve libc olmayan C ortamı. |
| **Glif** | Bir karakterin fonttaki görsel şekli (bit haritası). |
| **GOP** | Graphics Output Protocol. UEFI'nin grafik arayüzü; framebuffer adresini verir. |
| **Identity map** | Sanal adresin fiziksel adrese eşit olduğu sayfa eşlemesi. |
| **Kod noktası** | Unicode'da bir karakterin numarası (ör. ş = U+015F). |
| **map_key** | UEFI bellek haritasının sürüm numarası; `ExitBootServices` güncelini ister. |
| **MMIO** | Memory-Mapped I/O. Cihaz register'larına bellek adresleri üzerinden erişim. |
| **Pitch** | Framebuffer'da bir satırın bellekteki bayt uzunluğu (≥ genişlik × bayt/piksel). |
| **Port I/O** | x86'ya özgü, `in`/`out` komutlarıyla erişilen ayrı cihaz adres alanı. |
| **PSF** | PC Screen Font. Linux konsolunun bitmap font formatı. |
| **Red zone** | System V ABI'de yığın işaretçisinin altındaki, fonksiyonun izinsiz kullanabildiği 128 bayt. Kernel'de kapatılır. |
| **SGR** | Select Graphic Rendition. Renkleri ayarlayan ANSI escape komutu (`ESC [ ... m`). |
| **UTF-8** | Unicode karakterlerini 1-4 bayt ile kodlayan, ASCII uyumlu kodlama. |
