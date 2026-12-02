# config.mk — x86_64'e özel derleme ayarları (ana Makefile include eder).
# Yeni bir mimari eklerken arch/<mimari>/config.mk aynı değişkenleri tanımlar.

# --- Kernel ---
# -mno-red-zone          : Kesme, fonksiyonun yığın altındaki 128 baytını ezebilir
# -mgeneral-regs-only    : SSE/FPU register'ı kullanma; kesme anında bunları kaydetmemiz gerekmesin
# -fcf-protection=none   : Ubuntu'nun varsayılan CET (endbr64) eklemesini kapat
# (Bellek modeli varsayılan "small": kernel ilk 2 GiB'ta, 0x100000'da.)
# -fno-omit-frame-pointer -mno-omit-leaf-frame-pointer : Her fonksiyon RBP ile çerçeve
#                          kursun; hata ekranındaki çağrı yığını bu zinciri izler (kernel/core/ksym.c)
KERNEL_ARCH_CFLAGS := -mno-red-zone -mgeneral-regs-only -fcf-protection=none \
                      -fno-omit-frame-pointer -mno-omit-leaf-frame-pointer

# Giriş kodu NASM ile (*.asm). -g -F dwarf: GDB için debug bilgisi
KERNEL_AS      := nasm
KERNEL_ASFLAGS := -f elf64 -g -F dwarf

# --- UEFI bootloader ---
# Firmware'in çıkarılabilir medyada aradığı varsayılan dosya adı
EFI_BOOT_FILE  := BOOTX64.EFI
# objcopy çıktı formatı: PE32+ (x86-64)
EFI_PE_FORMAT  := pei-x86-64
