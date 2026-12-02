/*
 * main.c — UEFI bootloader (BOOTX64.EFI)
 *
 * Aşama 0: Firmware (OVMF) bu dosyadan üretilen BOOTX64.EFI'yi ESP'de bulur,
 * belleğe yükler ve efi_main() fonksiyonunu çağırır. Bu noktada işlemci
 * zaten 64-bit long mode'dadır, paging açıktır ve Boot Services kullanılabilir.
 *
 * Aşama 1: Memory map ve GOP framebuffer bilgisini firmware'den alır.
 *
 * Aşama 2: Kernel'i yükler ve kontrolü ona devreder:
 *   1) ESP'deki \kernel.elf dosyasını okur, ELF segmentlerini fiziksel
 *      adreslerine kopyalar.
 *   2) Framebuffer, ACPI ve memory map bilgisini platformdan bağımsız
 *      struct boot_info'ya (include/boot_info.h) çevirir.
 *   3) ExitBootServices() ile firmware'in Boot Services'ini kapatır.
 *      Bundan sonra makinenin tek sahibi biziz: Print yok, bellek ayırma yok.
 *   4) Kernel'in giriş noktasına boot_info adresiyle atlar. Geri dönüş yok.
 *
 * Not: Ekrana giden metinler bilerek ASCII'dir (Türkçe harf yok); OVMF'nin
 * konsol fontu ASCII dışı karakterleri göstermeyebilir.
 */

#include <efi.h>     /* UEFI tipleri ve tablo tanımları (EFI_SYSTEM_TABLE vb.) */
#include <efilib.h>  /* gnu-efi yardımcı kütüphanesi (InitializeLib, Print, BS, ST) */

#include "elf.h"
#include "boot_info.h"

/* Kernel dosyasının ESP'deki yolu. UEFI yollarında ayraç ters bölüdür. */
#define KERNEL_PATH L"\\kernel.elf"

/*
 * Kernel'in belleği için kendi bellek tipimiz. UEFI, 0x80000000 ve üstünü
 * işletim sistemine bırakır. Böylece memory map'te kernel bölgesi, bizim
 * bootloader'ın kendi imajından (EfiLoaderCode) ayırt edilebilir.
 */
#define KERNEL_MEMORY_TYPE 0x80000000U

/* Memory map, boot_info ayrıldıktan sonra birkaç girdi büyüyebilir;
 * boot_info'daki bölge dizisine bu kadar yedek yer bırakıyoruz. */
#define MEM_MAP_SPARE_ENTRIES 32

/*
 * Kernel'in giriş noktasının tipi. Bootloader gnu-efi ile derlendiği için
 * fonksiyon çağrı kuralını açıkça System V olarak belirtiyoruz: boot_info
 * adresi RDI register'ında gider. Kernel geri dönmez.
 */
typedef void (__attribute__((sysv_abi)) *kernel_entry_t)(struct boot_info *);

/* GetMemoryMap()'in döndürdüğü her şeyi bir arada tutan yapı. */
struct memory_map {
    EFI_MEMORY_DESCRIPTOR *buffer;  /* Tanımlayıcı (descriptor) dizisi */
    UINTN size;                     /* Haritanın bayt cinsinden gerçek boyutu */
    UINTN capacity;                 /* buffer için ayrılmış bayt sayısı */
    UINTN key;                      /* Haritanın "sürümü"; ExitBootServices() bunu ister */
    UINTN desc_size;                /* TEK bir tanımlayıcının boyutu (dikkat: sizeof'tan büyük olabilir!) */
    UINT32 desc_version;            /* Tanımlayıcı yapısının sürümü */
};

/* Yüklenen kernel hakkında bilgiler */
struct kernel_image {
    UINT64 entry;       /* Giriş noktası adresi */
    UINT64 phys_base;   /* Ayrılan bölgenin başı (4 KiB hizalı) */
    UINT64 phys_size;   /* Ayrılan bölgenin boyutu */
};

/*
 * Memory map'i mm->buffer'a alır. Tampon yetmezse büyütür.
 * İnce nokta: AllocatePool() çağrısının kendisi de haritaya yeni bir girdi
 * ekleyebilir (harita büyür). Bu yüzden birkaç tanımlayıcı fazladan yer
 * ayırırız ve yine de yetmezse döngüyle baştan deneriz.
 * Tampon yeterliyse hiç bellek ayırmaz: ExitBootServices() denemeleri
 * arasında tekrar çağrılabilmesi için bu önemli.
 */
static EFI_STATUS get_memory_map(struct memory_map *mm)
{
    EFI_STATUS status;

    for (;;) {
        mm->size = mm->capacity;  /* Girdi: tamponun boyutu, çıktı: haritanın boyutu */
        status = uefi_call_wrapper(BS->GetMemoryMap, 5, &mm->size, mm->buffer,
                                   &mm->key, &mm->desc_size, &mm->desc_version);
        if (status != EFI_BUFFER_TOO_SMALL)
            return status;

        /* Tampon küçük (ya da hiç yok): eskisini bırak, payla birlikte yeniden ayır. */
        if (mm->buffer != NULL)
            uefi_call_wrapper(BS->FreePool, 1, mm->buffer);
        mm->capacity = mm->size + 4 * mm->desc_size;
        status = uefi_call_wrapper(BS->AllocatePool, 3, EfiLoaderData,
                                   mm->capacity, (void **)&mm->buffer);
        if (EFI_ERROR(status)) {
            mm->buffer = NULL;
            mm->capacity = 0;
            return status;
        }
    }
}

/*
 * Bootloader'ın yüklendiği aygıttaki (ESP) bir dosyayı tamamen belleğe okur.
 * Zincir: ImageHandle → LoadedImage protokolü (hangi aygıttan yüklendik?)
 *         → o aygıtın SimpleFileSystem protokolü → kök dizin → dosya.
 */
static EFI_STATUS read_file(EFI_HANDLE image, CHAR16 *path, void **out_buf, UINTN *out_size)
{
    EFI_LOADED_IMAGE *loaded = NULL;
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *fs = NULL;
    EFI_FILE_HANDLE root = NULL, file = NULL;
    EFI_FILE_INFO *info = NULL;
    UINTN info_size = 0, size = 0;
    void *buf = NULL;
    EFI_STATUS status;

    status = uefi_call_wrapper(BS->HandleProtocol, 3, image, &LoadedImageProtocol,
                               (void **)&loaded);
    if (EFI_ERROR(status))
        return status;
    status = uefi_call_wrapper(BS->HandleProtocol, 3, loaded->DeviceHandle,
                               &FileSystemProtocol, (void **)&fs);
    if (EFI_ERROR(status))
        return status;
    status = uefi_call_wrapper(fs->OpenVolume, 2, fs, &root);
    if (EFI_ERROR(status))
        return status;
    status = uefi_call_wrapper(root->Open, 5, root, &file, path, EFI_FILE_MODE_READ, 0);
    if (EFI_ERROR(status))
        goto out;

    /* Dosya boyutunu öğren: EFI_FILE_INFO değişken boyutludur (sonunda dosya
     * adı var), bu yüzden yine "önce boyutu sor, sonra ayır" kalıbı. */
    status = uefi_call_wrapper(file->GetInfo, 4, file, &GenericFileInfo, &info_size, NULL);
    if (status != EFI_BUFFER_TOO_SMALL)
        goto out;
    status = uefi_call_wrapper(BS->AllocatePool, 3, EfiLoaderData, info_size, (void **)&info);
    if (EFI_ERROR(status))
        goto out;
    status = uefi_call_wrapper(file->GetInfo, 4, file, &GenericFileInfo, &info_size, info);
    if (EFI_ERROR(status))
        goto out;
    size = info->FileSize;

    status = uefi_call_wrapper(BS->AllocatePool, 3, EfiLoaderData, size, &buf);
    if (EFI_ERROR(status))
        goto out;
    /* Read(): okunan bayt sayısını size'a geri yazar. */
    status = uefi_call_wrapper(file->Read, 3, file, &size, buf);
    if (!EFI_ERROR(status) && size != info->FileSize)
        status = EFI_LOAD_ERROR;  /* Eksik okuma */
    if (EFI_ERROR(status)) {
        uefi_call_wrapper(BS->FreePool, 1, buf);
        goto out;
    }
    *out_buf = buf;
    *out_size = size;

out:
    if (info != NULL)
        uefi_call_wrapper(BS->FreePool, 1, info);
    if (file != NULL)
        uefi_call_wrapper(file->Close, 1, file);
    uefi_call_wrapper(root->Close, 1, root);
    return status;
}

/*
 * ELF dosyasını doğrular ve PT_LOAD segmentlerini fiziksel adreslerine yükler.
 * Kernel sabit bir fiziksel adrese bağlanmıştır (arch/x86_64/linker.ld);
 * UEFI belleği birebir eşlediği için (sanal = fiziksel) oraya doğrudan yazabiliriz.
 */
static EFI_STATUS load_elf(const UINT8 *file, UINTN file_size, struct kernel_image *k)
{
    const Elf64_Ehdr *eh = (const Elf64_Ehdr *)file;
    UINT64 lo = ~0ULL, hi = 0;
    EFI_STATUS status;

    /* --- Başlık doğrulama: yanlış/bozuk dosyaya atlamaktansa erken hata ver --- */
    if (file_size < sizeof(*eh) ||
        eh->e_ident[EI_MAG0] != 0x7F || eh->e_ident[1] != 'E' ||
        eh->e_ident[2] != 'L' || eh->e_ident[3] != 'F') {
        Print(L"HATA: ELF dosyasi degil\r\n");
        return EFI_LOAD_ERROR;
    }
    if (eh->e_ident[EI_CLASS] != ELFCLASS64 || eh->e_ident[EI_DATA] != ELFDATA2LSB ||
        eh->e_type != ET_EXEC || eh->e_machine != EM_X86_64) {
        Print(L"HATA: 64-bit little-endian x86_64 ET_EXEC bekleniyordu\r\n");
        return EFI_UNSUPPORTED;
    }
    if (eh->e_phentsize != sizeof(Elf64_Phdr) ||
        eh->e_phoff + (UINT64)eh->e_phnum * sizeof(Elf64_Phdr) > file_size) {
        Print(L"HATA: Program basliklari bozuk\r\n");
        return EFI_LOAD_ERROR;
    }

    const Elf64_Phdr *ph = (const Elf64_Phdr *)(file + eh->e_phoff);

    /* --- 1. geçiş: tüm PT_LOAD segmentlerini kapsayan adres aralığını bul.
     * Hepsini tek parça ayırıyoruz; böylece iki segment aynı 4 KiB sayfayı
     * paylaşsa bile ikinci AllocatePages() çakışmadan dolayı başarısız olmaz. */
    for (UINT16 i = 0; i < eh->e_phnum; i++) {
        if (ph[i].p_type != PT_LOAD || ph[i].p_memsz == 0)
            continue;
        if (ph[i].p_filesz > ph[i].p_memsz ||
            ph[i].p_offset + ph[i].p_filesz > file_size) {
            Print(L"HATA: Segment %d dosya sinirlarinin disinda\r\n", i);
            return EFI_LOAD_ERROR;
        }
        if (ph[i].p_paddr < lo)
            lo = ph[i].p_paddr;
        if (ph[i].p_paddr + ph[i].p_memsz > hi)
            hi = ph[i].p_paddr + ph[i].p_memsz;
    }
    if (hi == 0) {
        Print(L"HATA: Yuklenecek segment yok\r\n");
        return EFI_LOAD_ERROR;
    }
    if (eh->e_entry < lo || eh->e_entry >= hi) {
        Print(L"HATA: Giris noktasi 0x%lx segmentlerin disinda\r\n", eh->e_entry);
        return EFI_LOAD_ERROR;
    }

    /* AllocateAddress: "tam olarak bu fiziksel adresi ver". Bölge boş değilse
     * (firmware kullanıyorsa) hata döner; bu durumda kernel başka bir adrese
     * bağlanmalı. */
    EFI_PHYSICAL_ADDRESS base = lo & ~(UINT64)(EFI_PAGE_SIZE - 1);
    UINTN pages = EFI_SIZE_TO_PAGES(hi - base);
    status = uefi_call_wrapper(BS->AllocatePages, 4, AllocateAddress,
                               (UINTN)KERNEL_MEMORY_TYPE, pages, &base);
    if (EFI_ERROR(status)) {
        Print(L"HATA: 0x%lx adresinde %ld sayfa ayrilamadi: %r\r\n",
              lo & ~(UINT64)(EFI_PAGE_SIZE - 1), (UINT64)pages, status);
        return status;
    }

    /* Önce tüm bölgeyi sıfırla: .bss (memsz > filesz kısmı) ve segmentler
     * arasındaki boşluklar sıfır olmalı. C, global değişkenlerin 0 başladığını varsayar. */
    ZeroMem((void *)(UINTN)base, pages * EFI_PAGE_SIZE);

    /* --- 2. geçiş: segmentlerin dosyadaki içeriğini kopyala --- */
    for (UINT16 i = 0; i < eh->e_phnum; i++) {
        if (ph[i].p_type != PT_LOAD || ph[i].p_memsz == 0)
            continue;
        /* gnu-efi'nin CopyMem'i kaynağı const almıyor; yalnızca okuyor, cast güvenli. */
        CopyMem((void *)(UINTN)ph[i].p_paddr, (void *)(file + ph[i].p_offset),
                ph[i].p_filesz);
        Print(L"  Segment: 0x%08lx  dosya %6ld  bellek %6ld bayt  izin %c%c%c\r\n",
              ph[i].p_paddr, ph[i].p_filesz, ph[i].p_memsz,
              (ph[i].p_flags & 4) ? 'R' : '-', (ph[i].p_flags & 2) ? 'W' : '-',
              (ph[i].p_flags & 1) ? 'X' : '-');
    }

    k->entry = eh->e_entry;
    k->phys_base = base;
    k->phys_size = pages * EFI_PAGE_SIZE;
    return EFI_SUCCESS;
}

/*
 * GOP (Graphics Output Protocol): UEFI'nin grafik ekran arayüzü.
 * Asıl değerli bilgi FrameBufferBase'tir: ExitBootServices()'ten sonra
 * GOP fonksiyonları kullanılamaz, ama bu fiziksel adrese yazmaya devam
 * ederek ekrana çizebiliriz.
 */
static EFI_STATUS get_gop(EFI_GRAPHICS_OUTPUT_PROTOCOL **gop)
{
    /* LocateProtocol: Sistemde bu GUID'i sağlayan ilk protokol örneğini bul. */
    return uefi_call_wrapper(BS->LocateProtocol, 3, &GraphicsOutputProtocol,
                             NULL, (void **)gop);
}

/* Bir renk maskesini (ör. 0x00FF0000) kaydırma + bit sayısına çevirir (16, 8). */
static void mask_to_shift_size(UINT32 mask, UINT8 *shift, UINT8 *size)
{
    *shift = mask ? (UINT8)__builtin_ctz(mask) : 0;       /* En düşük 1 bitinin konumu */
    *size  = (UINT8)__builtin_popcount(mask);             /* Kaç bit 1 */
}

/* GOP mod bilgisini platformdan bağımsız framebuffer_info'ya çevirir. */
static void fill_framebuffer_info(EFI_GRAPHICS_OUTPUT_PROTOCOL *gop,
                                  struct framebuffer_info *fb)
{
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *info = gop->Mode->Info;
    EFI_PIXEL_BITMASK m;

    ZeroMem(fb, sizeof(*fb));
    switch (info->PixelFormat) {
    case PixelBlueGreenRedReserved8BitPerColor:
        /* Bellekte bayt sırası B,G,R,X → 32-bit değer 0xXXRRGGBB */
        m = (EFI_PIXEL_BITMASK){ 0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000 };
        break;
    case PixelRedGreenBlueReserved8BitPerColor:
        /* Bellekte bayt sırası R,G,B,X → 32-bit değer 0xXXBBGGRR */
        m = (EFI_PIXEL_BITMASK){ 0x000000FF, 0x0000FF00, 0x00FF0000, 0xFF000000 };
        break;
    case PixelBitMask:
        m = info->PixelInformation;  /* Firmware maskeleri kendisi veriyor */
        break;
    default:
        return;  /* PixelBltOnly: doğrudan erişilebilir framebuffer yok, base = 0 */
    }

    /* Piksel boyutu: maskelerdeki en yüksek bit, 8'in katına yuvarlanır. */
    UINT32 all = m.RedMask | m.GreenMask | m.BlueMask | m.ReservedMask;
    fb->bpp = ((32 - __builtin_clz(all)) + 7) & ~7U;

    fb->base   = gop->Mode->FrameBufferBase;
    fb->size   = gop->Mode->FrameBufferSize;
    fb->width  = info->HorizontalResolution;
    fb->height = info->VerticalResolution;
    /* PixelsPerScanLine görünür genişlikten büyük olabilir (hizalama dolgusu). */
    fb->pitch  = info->PixelsPerScanLine * (fb->bpp / 8);
    mask_to_shift_size(m.RedMask,   &fb->red_shift,   &fb->red_size);
    mask_to_shift_size(m.GreenMask, &fb->green_shift, &fb->green_size);
    mask_to_shift_size(m.BlueMask,  &fb->blue_shift,  &fb->blue_size);
}

/*
 * ACPI RSDP adresini bul. UEFI, ACPI/SMBIOS/DTB gibi tabloları
 * SystemTable->ConfigurationTable dizisinde GUID → adres çiftleri olarak verir.
 * ACPI 2.0+ tablosu tercih edilir (64-bit adresler içerir), yoksa 1.0'a düşülür.
 */
static UINT64 find_acpi_rsdp(void)
{
    EFI_GUID acpi20 = ACPI_20_TABLE_GUID;
    UINT64 rsdp1 = 0;

    for (UINTN i = 0; i < ST->NumberOfTableEntries; i++) {
        EFI_CONFIGURATION_TABLE *t = &ST->ConfigurationTable[i];
        if (CompareMem(&t->VendorGuid, &acpi20, sizeof(EFI_GUID)) == 0)
            return (UINT64)(UINTN)t->VendorTable;
        if (CompareMem(&t->VendorGuid, &AcpiTableGuid, sizeof(EFI_GUID)) == 0)
            rsdp1 = (UINT64)(UINTN)t->VendorTable;
    }
    return rsdp1;
}

/* UEFI bellek tipini kernel'in sade tipine çevirir (bkz. include/boot_info.h). */
static UINT32 convert_memory_type(UINT32 uefi_type)
{
    switch (uefi_type) {
    case EfiConventionalMemory:
        return MEM_USABLE;
    /* Bu bölgelerde firmware'in sayfa tabloları, GDT/IDT, şu anki yığın
     * ve boot_info duruyor. Kernel bunları kendi yapılarını kurduktan sonra
     * geri kazanabilir; o zamana kadar dokunmamalı. */
    case EfiLoaderCode:
    case EfiLoaderData:
    case EfiBootServicesCode:
    case EfiBootServicesData:
        return MEM_BOOTLOADER_RECLAIMABLE;
    case KERNEL_MEMORY_TYPE:
        return MEM_KERNEL;
    case EfiACPIReclaimMemory:
        return MEM_ACPI_RECLAIMABLE;
    case EfiACPIMemoryNVS:
        return MEM_ACPI_NVS;
    case EfiMemoryMappedIO:
    case EfiMemoryMappedIOPortSpace:
        return MEM_MMIO;
    case EfiUnusableMemory:
        return MEM_BAD;
    /* RuntimeServicesCode/Data: UEFI runtime servisleri (saat, NVRAM değişkenleri)
     * ExitBootServices'ten sonra da yaşar. Kullanmasak da üzerine yazmıyoruz. */
    default:
        return MEM_RESERVED;
    }
}

/*
 * UEFI memory map'ini boot_info->mem_map[]'e çevirir. Aynı tipteki bitişik
 * bölgeleri birleştirir (UEFI haritası çok parçalıdır; ~118 girdi birkaç
 * düzine bölgeye iner). Firmware servisi çağırmaz, yalnızca bellek okur/yazar:
 * bu yüzden GetMemoryMap ile ExitBootServices arasında güvenle çalışır.
 * Kapasite yetmezse FALSE döner.
 */
static BOOLEAN convert_memory_map(const struct memory_map *mm, struct boot_info *bi,
                                  UINTN capacity)
{
    UINTN count = mm->size / mm->desc_size;
    UINTN n = 0;

    for (UINTN i = 0; i < count; i++) {
        /* Dizi indeksiyle (buffer[i]) DEĞİL, desc_size adımlarıyla ilerle:
         * firmware, yapının sonuna alan ekleyebilir. */
        EFI_MEMORY_DESCRIPTOR *d =
            (EFI_MEMORY_DESCRIPTOR *)((UINT8 *)mm->buffer + i * mm->desc_size);
        UINT32 type = convert_memory_type(d->Type);
        UINT64 length = d->NumberOfPages * EFI_PAGE_SIZE;  /* UEFI sayfası her zaman 4 KiB */

        struct mem_region *prev = n ? &bi->mem_map[n - 1] : NULL;
        if (prev && prev->type == type && prev->base + prev->length == d->PhysicalStart) {
            prev->length += length;  /* Bitişik ve aynı tip: birleştir */
            continue;
        }
        if (n == capacity)
            return FALSE;
        bi->mem_map[n].base = d->PhysicalStart;
        bi->mem_map[n].length = length;
        bi->mem_map[n].type = type;
        bi->mem_map[n].reserved = 0;
        n++;
    }
    bi->mem_region_count = n;
    return TRUE;
}

/*
 * efi_main: Uygulamanın giriş noktası.
 *   ImageHandle : Firmware'in bu uygulamaya verdiği "kimlik" (handle).
 *   SystemTable : Tüm UEFI servislerine (konsol, bellek, boot/runtime
 *                 servisleri) ulaştığımız ana tablo.
 *
 * Çağrı kuralları (ABI) — dikkat:
 *   Firmware BOOTX64.EFI'nin giriş noktasını Microsoft x64 ABI'siyle çağırır
 *   (argümanlar RCX, RDX). Asıl giriş noktası gnu-efi'nin crt0'ıdır (_start):
 *   relocation'ları düzeltir ve argümanları RDI, RSI'ya taşıyıp libgnuefi'deki
 *   _entry'yi, o da efi_main'i System V ABI'siyle çağırır. Bu yüzden efi_main
 *   EFIAPI (= ms_abi) DEĞİLDİR; düz bir C fonksiyonudur.
 *   Firmware'in fonksiyonları (BS->..., ConOut->...) ise EFIAPI'dir; derleyici
 *   onları başlıklardaki ms_abi bildirimi sayesinde doğru çağırır.
 */
EFI_STATUS efi_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
    struct memory_map mm = { 0 };
    struct kernel_image kernel;
    struct boot_info *bi = NULL;
    EFI_GRAPHICS_OUTPUT_PROTOCOL *gop = NULL;
    void *file = NULL;
    UINTN file_size = 0, region_capacity;
    EFI_STATUS status;

    /* gnu-efi'nin global değişkenlerini (ST, BS, RT) doldurur.
     * Print() gibi yardımcılar bunlara ihtiyaç duyar. */
    InitializeLib(ImageHandle, SystemTable);

    /* Ekranı temizle. ConOut = "Console Output" protokolü (metin modu çıkışı).
     * uefi_call_wrapper: gnu-efi uyumluluk makrosu; GNU_EFI_USE_MS_ABI modunda
     * doğrudan çağrıya dönüşür (ms_abi dönüşümünü derleyici yapar). */
    uefi_call_wrapper(SystemTable->ConOut->ClearScreen, 1, SystemTable->ConOut);

    /* Watchdog zamanlayıcısını kapat. UEFI, boot uygulamasını varsayılan
     * olarak 5 dakika sonra yeniden başlatır. (ExitBootServices de kapatır,
     * ama bir hata olup halt'ta beklersek yeniden başlamasın.) */
    uefi_call_wrapper(SystemTable->BootServices->SetWatchdogTimer, 4, 0, 0, 0, NULL);

    /* Hdr.Revision üst 16 bit = ana sürüm, alt 16 bit = alt sürüm (ör. 2.70 → 0x00020046). */
    Print(L"UEFI bootloader - Asama 2\r\n");
    Print(L"Firmware: %s (UEFI %d.%d)\r\n", SystemTable->FirmwareVendor,
          SystemTable->Hdr.Revision >> 16, SystemTable->Hdr.Revision & 0xFFFF);

    /* 1) Kernel dosyasını oku ve yükle */
    status = read_file(ImageHandle, KERNEL_PATH, &file, &file_size);
    if (EFI_ERROR(status)) {
        Print(L"HATA: %s okunamadi: %r\r\n", KERNEL_PATH, status);  /* %r = EFI_STATUS'u metne çevirir */
        goto halt;
    }
    Print(L"Kernel: %s (%ld bayt)\r\n", KERNEL_PATH, (UINT64)file_size);
    status = load_elf(file, file_size, &kernel);
    if (EFI_ERROR(status))
        goto halt;
    uefi_call_wrapper(BS->FreePool, 1, file);  /* Segmentler kopyalandı, dosyaya gerek yok */
    Print(L"Kernel yuklendi: 0x%lx - 0x%lx, giris 0x%lx\r\n", kernel.phys_base,
          kernel.phys_base + kernel.phys_size, kernel.entry);

    /* 2) GOP framebuffer */
    status = get_gop(&gop);
    if (EFI_ERROR(status)) {
        Print(L"HATA: GOP bulunamadi: %r\r\n", status);
        goto halt;
    }

    /* 3) boot_info için yer ayır. Bölge dizisinin boyutu memory map'e bağlı;
     * önce haritayı alıp kaç girdi olduğunu öğreniyoruz. Bu AllocatePool
     * haritayı değiştirir, o yüzden yedek girdi payı bırakıyoruz. */
    status = get_memory_map(&mm);
    if (EFI_ERROR(status)) {
        Print(L"HATA: GetMemoryMap basarisiz: %r\r\n", status);
        goto halt;
    }
    region_capacity = mm.size / mm.desc_size + MEM_MAP_SPARE_ENTRIES;
    status = uefi_call_wrapper(BS->AllocatePool, 3, EfiLoaderData,
                               sizeof(struct boot_info) + region_capacity * sizeof(struct mem_region),
                               (void **)&bi);
    if (EFI_ERROR(status)) {
        Print(L"HATA: boot_info icin bellek ayrilamadi: %r\r\n", status);
        goto halt;
    }
    ZeroMem(bi, sizeof(*bi));
    bi->magic = BOOT_INFO_MAGIC;
    bi->version = BOOT_INFO_VERSION;
    fill_framebuffer_info(gop, &bi->fb);
    bi->acpi_rsdp = find_acpi_rsdp();
    bi->dtb = 0;  /* PC'de Device Tree yok */
    bi->kernel_phys_base = kernel.phys_base;
    bi->kernel_phys_size = kernel.phys_size;

    Print(L"Framebuffer: %dx%d, pitch %d bayt, %d bpp, 0x%lx\r\n", bi->fb.width,
          bi->fb.height, bi->fb.pitch, bi->fb.bpp, bi->fb.base);
    Print(L"ACPI RSDP  : 0x%lx\r\n", bi->acpi_rsdp);
    /* Bu, firmware konsoluna yazdığımız SON satır. Bundan sonraki her Print
     * bellek ayırabilir ve memory map key'ini geçersiz kılabilir. */
    Print(L"ExitBootServices cagriliyor, kernel'e geciliyor...\r\n");

    /*
     * 4) ExitBootServices. Kritik kural: GetMemoryMap ile ExitBootServices
     * arasında haritayı değiştirebilecek HİÇBİR şey yapılmamalı (Print, bellek
     * ayırma...). Yine de firmware arka planda (ör. bir zamanlayıcı olayında)
     * bellek ayırmış olabilir; o zaman key eskir ve EFI_INVALID_PARAMETER döner.
     * Çözüm: haritayı tekrar alıp yeniden denemek. Spesifikasyona göre başarısız
     * bir denemeden sonra yalnızca bellek servisleri (GetMemoryMap) çağrılabilir;
     * Print bile yasak. Bu yüzden hata mesajlarını yalnızca ilk denemede yazıyoruz.
     */
    for (int attempt = 0; ; attempt++) {
        status = get_memory_map(&mm);
        if (EFI_ERROR(status)) {
            if (attempt == 0)
                Print(L"HATA: GetMemoryMap basarisiz: %r\r\n", status);
            goto halt;
        }
        if (!convert_memory_map(&mm, bi, region_capacity)) {
            if (attempt == 0)
                Print(L"HATA: boot_info bellek haritasina sigmiyor\r\n");
            goto halt;
        }
        status = uefi_call_wrapper(BS->ExitBootServices, 2, ImageHandle, mm.key);
        if (!EFI_ERROR(status))
            break;
        if (attempt >= 4)
            goto halt;  /* Vazgeç; artık ekrana yazamayız bile */
    }

    /* --- Buradan sonra Boot Services YOK. BS, ConOut, Print kullanılamaz. ---
     * Kernel'e atla. Bu çağrı geri dönmez. */
    ((kernel_entry_t)(UINTN)kernel.entry)(bi);

halt:
    /* Hata durumunda sonsuz döngüde bekle.
     * "hlt" işlemciyi bir sonraki kesmeye kadar uyutur (CPU'yu %100 yakmaz).
     * Kesme gelince uyanır, döngü sayesinde tekrar uyur. */
    for (;;) {
        __asm__ volatile ("hlt");
    }

    return EFI_SUCCESS; /* Buraya asla ulaşılmaz. */
}
