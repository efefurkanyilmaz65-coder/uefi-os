# Makefile — Bootloader (BOOTX64.EFI) ve kernel (kernel.elf) derler, QEMU+OVMF'de çalıştırır.
#
# Bootloader zinciri: main.c --gcc--> .o --ld--> .so (ELF)
#                     --objcopy--> BOOTX64.EFI (PE32+, UEFI'nin anladığı format)
# Kernel zinciri    : *.c --gcc--> .o, *.asm --nasm--> .o --ld + linker.ld--> kernel.elf
#
# Her ikisi de ESP klasörüne kopyalanır:
#   build/<mimari>/esp/EFI/BOOT/BOOTX64.EFI   (firmware bunu çalıştırır)
#   build/<mimari>/esp/kernel.elf             (bootloader bunu yükler)
#
# Mimariye özel ayarlar arch/<mimari>/config.mk dosyasındadır.

ARCH        ?= x86_64
ifeq ($(wildcard arch/$(ARCH)/config.mk),)
$(error ARCH=$(ARCH) henuz desteklenmiyor (arch/$(ARCH)/config.mk yok))
endif
include arch/$(ARCH)/config.mk

BUILD_DIR   := build/$(ARCH)
ESP_DIR     := $(BUILD_DIR)/esp
EFI_TARGET  := $(ESP_DIR)/EFI/BOOT/$(EFI_BOOT_FILE)
KERNEL_ELF  := $(BUILD_DIR)/kernel.elf
KERNEL_ESP  := $(ESP_DIR)/kernel.elf

CC          := gcc
LD          := ld
OBJCOPY     := objcopy

# ======================= Bootloader (gnu-efi) =======================

# gnu-efi dosyalarının yolları (Ubuntu paketi).
# (Make'te satır sonu yorumu, değerin sonuna boşluk eklediği için yorumlar ayrı satırda.)
EFI_INC     := /usr/include/efi
EFI_LIB     := /usr/lib
# Gerçek giriş noktası (_start): relocation'ları düzeltip efi_main'i çağırır
EFI_CRT0    := $(EFI_LIB)/crt0-efi-$(ARCH).o
# Bölüm yerleşimini tanımlayan linker script
EFI_LDS     := $(EFI_LIB)/elf_$(ARCH)_efi.lds

# -ffreestanding        : Hosted libc ortamı varsayma
# -fpic                 : Konumdan bağımsız kod; firmware bizi herhangi bir adrese yükleyebilir
# -fshort-wchar         : wchar_t 2 bayt olsun (UEFI CHAR16 = UTF-16)
# -mno-red-zone         : Kesmeler yığının "red zone"unu bozabilir; firmware/kernel kodunda kapalı olmalı
# -fno-stack-protector  : __stack_chk_fail gibi libc sembollerine ihtiyaç duyma
# -maccumulate-outgoing-args : MS ABI çağrıları için önerilen yığın düzeni
# -Iinclude             : Kernel ile ortak başlıklar (boot_info.h)
# -DGNU_EFI_USE_MS_ABI  : EFIAPI = __attribute__((ms_abi)). UEFI firmware fonksiyonları
#                         ve Debian'ın libefi.a'sındaki EFIAPI fonksiyonlar (CopyMem, SetMem...)
#                         Microsoft x64 ABI'siyle derlenmiş; başlıklar da öyle demeli.
#   Not: Eski -DEFI_FUNCTION_WRAPPER modunda EFIAPI boş kalır (System V) ve
#   CopyMem gibi kütüphane fonksiyonları yanlış register'lardan argüman okur
#   (Aşama 2'de kernel'in belleğe hiç kopyalanmamasının nedeni buydu).
BOOT_CFLAGS := -I$(EFI_INC) -I$(EFI_INC)/$(ARCH) -Iinclude \
               -std=c11 -O2 -Wall -Wextra -MMD -MP \
               -ffreestanding -fpic -fshort-wchar -mno-red-zone \
               -fno-stack-protector -fno-stack-check -fno-strict-aliasing \
               -maccumulate-outgoing-args -DGNU_EFI_USE_MS_ABI

# -shared -Bsymbolic : Paylaşımlı nesne üret; relocation'ları crt0 çalışma anında düzeltir
# -nostdlib          : Sistem libc'sini bağlama
BOOT_LDFLAGS := -nostdlib -znocombreloc -shared -Bsymbolic \
                -T $(EFI_LDS) -L $(EFI_LIB)
BOOT_LIBS    := -lgnuefi -lefi

# objcopy: ELF'ten yalnızca gereken bölümleri alıp PE32+ EFI uygulamasına çevir.
# -O pei-x86-64   = yalnızca ÇIKTI formatı PE32+ (girdi ELF otomatik tanınır).
#   Not: eski örneklerdeki "--target efi-app-x86_64" hem girdi hem çıktıyı
#   ayarlar ve binutils 2.46'da bu hedef adı yok; o yüzden kullanmıyoruz.
# --subsystem=10  = EFI_APPLICATION
OBJCOPY_FLAGS := -j .text -j .sdata -j .data -j .rodata -j .dynamic -j .dynsym \
                 -j .rel -j .rela -j .rel.* -j .rela.* -j .reloc \
                 -O $(EFI_PE_FORMAT) --subsystem=10

BOOT_OBJ    := $(BUILD_DIR)/boot/main.o

# ======================= Kernel (freestanding) =======================

# Ortak kernel kodu (kernel/ ve TÜM alt klasörleri) + seçilen mimarinin kodu
# (arch/<mimari>/ ve TÜM alt klasörleri). find ile arandığı için yeni bir alt klasör
# (ör. kernel/shell/) açıp içine .c koymak yeterli; Makefile'a dokunmaya gerek yok.
# sort: derleme sırası her makinede aynı olsun.
KERNEL_SRC_C   := $(sort $(shell find kernel arch/$(ARCH) -name '*.c'))
KERNEL_SRC_ASM := $(sort $(shell find arch/$(ARCH) -name '*.asm'))
KERNEL_OBJ     := $(patsubst %.c,$(BUILD_DIR)/kernel/%.o,$(KERNEL_SRC_C)) \
                  $(patsubst %.asm,$(BUILD_DIR)/kernel/%.asm.o,$(KERNEL_SRC_ASM))
KERNEL_LDS     := arch/$(ARCH)/linker.ld

# gcc'nin kendi başlık klasörü: stdint.h, stddef.h, stdarg.h, stdbool.h gibi
# libc'ye ihtiyaç duymayan "freestanding" başlıklar burada.
GCC_INCLUDE    := $(shell $(CC) -print-file-name=include)

# -nostdinc -isystem $(GCC_INCLUDE) : Sistem başlıklarını (/usr/include = glibc) ARAMA,
#                          yalnızca gcc'nin freestanding başlıklarını kullan. Böylece
#                          kernel'e yanlışlıkla glibc girmesi derleme hatası olur.
# -Ikernel/include       : Kernel'in kendi başlıkları (string.h, kprintf.h, arch.h ...)
# -fno-pie -fno-pic      : Kernel sabit adrese bağlanır; Ubuntu gcc'si varsayılan PIE üretir
# -fno-asynchronous-unwind-tables : C++ istisnası/backtrace tabloları (.eh_frame) gereksiz
# -fno-tree-loop-distribute-patterns : Döngüleri memset/memcpy çağrısına çevirme (bkz. kernel/lib/string.c)
# -Wmissing-prototypes   : Başlıkta bildirilmemiş global fonksiyon = uyarı (static unutulmasın)
# -g                     : GDB için debug bilgisi (dosyada kalır, belleğe yüklenmez)
# -Iarch/$(ARCH)         : Mimarinin iç başlığı (x86_64.h); yalnızca arch/ altındaki kod kullanır
KERNEL_CFLAGS := -nostdinc -isystem $(GCC_INCLUDE) -Iinclude -Ikernel/include -Iarch/$(ARCH) \
                 -std=c11 -O2 -g -Wall -Wextra -Wmissing-prototypes -Wstrict-prototypes \
                 -MMD -MP \
                 -ffreestanding -fno-pie -fno-pic -fno-stack-protector -fno-stack-check \
                 -fno-asynchronous-unwind-tables -fno-unwind-tables \
                 -fno-tree-loop-distribute-patterns \
                 $(KERNEL_ARCH_CFLAGS)

# Düz "make" her zaman "all" hedefini derlesin. Aşağıdaki damga kuralları (crash.src,
# demo.src) "all"dan önce tanımlandığı için bu satır olmasa varsayılan hedef onlar olurdu.
.DEFAULT_GOAL := all

# Gösterim için bilerek istisna üretmek: make run CRASH=ud  (de, ud, gp, pf, bp)
# Değer değişince main.c yeniden derlensin diye bir damga dosyası kullanılır.
CRASH ?=
ifneq ($(CRASH),)
$(BUILD_DIR)/kernel/kernel/core/main.o: KERNEL_CFLAGS += -DCRASH_TEST='"$(CRASH)"'
endif
$(BUILD_DIR)/crash.src: FORCE
	@mkdir -p $(dir $@)
	@echo '$(CRASH)' | cmp -s - $@ || echo '$(CRASH)' > $@
$(BUILD_DIR)/kernel/kernel/core/main.o: $(BUILD_DIR)/crash.src

# Grafik gösterimi: make run DEMO=kar  (dönen 3D kar tanesi, Esc ile konsola döner)
DEMO ?=
ifeq ($(DEMO),kar)
$(BUILD_DIR)/kernel/kernel/core/main.o: KERNEL_CFLAGS += -DSNOW_DEMO
endif
# make run DEMO=konus : sistem açılır açılmaz konuşarak kendini tanıtır
ifeq ($(DEMO),konus)
$(BUILD_DIR)/kernel/kernel/core/main.o: KERNEL_CFLAGS += -DTALK_DEMO
endif
$(BUILD_DIR)/demo.src: FORCE
	@mkdir -p $(dir $@)
	@echo '$(DEMO)' | cmp -s - $@ || echo '$(DEMO)' > $@
$(BUILD_DIR)/kernel/kernel/core/main.o: $(BUILD_DIR)/demo.src

# Kernel'e gömülen konsol fontu (PSF1/PSF2). Sistemin console-setup-linux paketinden
# alınır, depoya kopyalanmaz. Lat15-Terminus16: 8x16, Türkçe harfler + kutu çizimi var.
# Terminus Font: SIL Open Font License 1.1, (c) Dimitar Toshkov Zhekov.
# Başka font denemek için: make FONT_SRC=/usr/share/consolefonts/Uni2-Terminus16.psf.gz
FONT_SRC       ?= /usr/share/consolefonts/Lat15-Terminus16.psf.gz
FONT_PSF       := $(BUILD_DIR)/font.psf
FONT_OBJ       := $(BUILD_DIR)/kernel/kernel/video/font_data.o

# konuş komutunun kaydı ve altyazısı da çekirdeğe gömülür (kernel/demo/konus.c).
$(BUILD_DIR)/kernel/kernel/demo/konus.o: ses/konus.wav ses/konus.txt

# -static -nostdlib        : Tek parça, hiçbir kütüphaneye bağlı olmayan ELF
# -z max-page-size=0x1000  : Segment hizası 4 KiB (varsayılan 2 MiB değil)
# --build-id=none          : Gereksiz .note bölümü üretme
KERNEL_LDFLAGS := -nostdlib -static -T $(KERNEL_LDS) -z max-page-size=0x1000 --build-id=none

# ======================= Kurallar =======================

.PHONY: all run test clean FORCE

all: $(EFI_TARGET) $(KERNEL_ESP)

# --- Bootloader ---
$(BOOT_OBJ): boot/uefi/main.c
	@mkdir -p $(dir $@)
	$(CC) $(BOOT_CFLAGS) -c $< -o $@

$(BUILD_DIR)/bootloader.so: $(BOOT_OBJ)
	$(LD) $(BOOT_LDFLAGS) $(EFI_CRT0) $< -o $@ $(BOOT_LIBS)

$(BUILD_DIR)/bootloader.efi: $(BUILD_DIR)/bootloader.so
	$(OBJCOPY) $(OBJCOPY_FLAGS) $< $@

# --- Kernel ---
$(BUILD_DIR)/kernel/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(KERNEL_CFLAGS) -c $< -o $@

$(BUILD_DIR)/kernel/%.asm.o: %.asm
	@mkdir -p $(dir $@)
	$(KERNEL_AS) $(KERNEL_ASFLAGS) $< -o $@

# Font: .gz'yi aç. FONT_SRC değişince yeniden açılsın diye kullanılan yol
# bir damga dosyasına yazılır (yalnızca değer değişirse dosya güncellenir).
$(BUILD_DIR)/font.src: FORCE
	@mkdir -p $(dir $@)
	@echo '$(FONT_SRC)' | cmp -s - $@ || echo '$(FONT_SRC)' > $@

$(FONT_PSF): $(FONT_SRC) $(BUILD_DIR)/font.src
	gzip -dc $< > $@

# kernel/video/font_data.c dosyayı .incbin ile içeri alır: font değişince yeniden derlenmeli.
$(FONT_OBJ): $(FONT_PSF)
$(FONT_OBJ): KERNEL_CFLAGS += -DFONT_FILE='"$(FONT_PSF)"'

# Çekirdek iki geçişte bağlanır (hata ekranında fonksiyon adları için, bkz. kernel/core/ksym.c):
#   1. geçiş: boş sembol tablosuyla bağla → kernel.pass1.elf
#   nm ile fonksiyon adlarını ve adreslerini çıkar → ksyms.c (tools/gen_ksyms.sh)
#   2. geçiş: gerçek tabloyla yeniden bağla → kernel.elf
# Sembol tablosu .rodata'ya girer, .text ondan önce geldiği için fonksiyon adresleri
# iki geçişte aynı kalır. Kural bunu yine de denetler: değişirse derleme durur.
KSYMS_EMPTY_C := $(BUILD_DIR)/ksyms_empty.c
KSYMS_C       := $(BUILD_DIR)/ksyms.c
KERNEL_PASS1  := $(BUILD_DIR)/kernel.pass1.elf

$(KSYMS_EMPTY_C): tools/gen_ksyms.sh
	@mkdir -p $(dir $@)
	sh tools/gen_ksyms.sh < /dev/null > $@

$(BUILD_DIR)/%.o: $(BUILD_DIR)/%.c
	$(CC) $(KERNEL_CFLAGS) -c $< -o $@

$(KERNEL_PASS1): $(KERNEL_OBJ) $(BUILD_DIR)/ksyms_empty.o $(KERNEL_LDS)
	$(LD) $(KERNEL_LDFLAGS) $(KERNEL_OBJ) $(BUILD_DIR)/ksyms_empty.o -o $@

$(KSYMS_C): $(KERNEL_PASS1) tools/gen_ksyms.sh
	nm -n $< | sh tools/gen_ksyms.sh > $@

$(KERNEL_ELF): $(KERNEL_OBJ) $(BUILD_DIR)/ksyms.o $(KERNEL_LDS) $(KERNEL_PASS1)
	$(LD) $(KERNEL_LDFLAGS) $(KERNEL_OBJ) $(BUILD_DIR)/ksyms.o -o $@
	@nm -n $(KERNEL_PASS1) | grep ' [tT] ' > $(BUILD_DIR)/text1.sym; \
	 nm -n $@ | grep ' [tT] ' > $(BUILD_DIR)/text2.sym; \
	 cmp -s $(BUILD_DIR)/text1.sym $(BUILD_DIR)/text2.sym || \
	 { echo "HATA: fonksiyon adresleri iki geçiş arasında değişti"; rm -f $@; exit 1; }

# --- ESP (EFI System Partition) dizin yapısı; QEMU bunu sanal FAT disk olarak sunar ---
$(EFI_TARGET): $(BUILD_DIR)/bootloader.efi
	@mkdir -p $(dir $@)
	cp $< $@

$(KERNEL_ESP): $(KERNEL_ELF)
	@mkdir -p $(dir $@)
	cp $< $@

# -MMD ile üretilen başlık bağımlılıkları (.h değişince ilgili .c yeniden derlenir)
-include $(BOOT_OBJ:.o=.d) $(KERNEL_OBJ:.o=.d)

run: all
	./run.sh

test: all
	./run.sh --test

clean:
	rm -rf build
