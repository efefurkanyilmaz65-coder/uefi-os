#!/usr/bin/env bash
# run.sh — BOOTX64.EFI'yi QEMU + OVMF ile çalıştırır.
#   ./run.sh         : Pencereli mod (make run)
#   ./run.sh --test  : Headless mod (make test). Yazının ekrana geldiğini
#                      seri port logundan doğrular ve ekran görüntüsü alır.
set -euo pipefail
cd "$(dirname "$0")"

BUILD=build/x86_64
ESP=$BUILD/esp
EXPECTED="Kernel: Asama 4 tamamlandi"   # kernel/core/main.c sonunda yazdırılır (bootloader değil!)

# OVMF firmware dosyaları (Ubuntu 'ovmf' paketi).
#  CODE: firmware kodu, salt okunur.
#  VARS: UEFI değişkenleri (boot sırası vb.). Yazılabilir olduğu için
#        sistem dosyasını değil, build/ içindeki kopyasını kullanırız.
OVMF_CODE=/usr/share/OVMF/OVMF_CODE_4M.fd
OVMF_VARS_SRC=/usr/share/OVMF/OVMF_VARS_4M.fd
OVMF_VARS=$BUILD/OVMF_VARS_4M.fd

[ -f "$ESP/EFI/BOOT/BOOTX64.EFI" ] || { echo "Önce 'make' çalıştırın."; exit 1; }
[ -f "$OVMF_VARS" ] || cp "$OVMF_VARS_SRC" "$OVMF_VARS"

# /dev/kvm yazılabilirse donanım hızlandırma (KVM), değilse yazılım emülasyonu (TCG).
# WSL2'de /dev/kvm var ama kullanıcı 'kvm' grubunda değilse yazılamaz → TCG. // kvm ve TCG: QEMU'nun iki farklı hızlandırma modu. KVM, Linux çekirdeği tarafından sağlanan donanım hızlandırmasıdır ve sanal makinelerin daha hızlı çalışmasını sağlar. TCG (Tiny Code Generator), yazılım tabanlı bir emülasyon yöntemidir ve donanım hızlandırması yoksa kullanılır.
if [ -w /dev/kvm ]; then ACCEL=kvm; else ACCEL=tcg; fi

QEMU_ARGS=(
    -machine q35 -accel "$ACCEL" -m 256M  # Q35 anakart modeli, 256 MB RAM
    # pflash: OVMF'yi gerçek bir anakarttaki flash çipi gibi bağla.
    -drive if=pflash,format=raw,unit=0,readonly=on,file="$OVMF_CODE"   # OVMF kodu salt okunur
    -drive if=pflash,format=raw,unit=1,file="$OVMF_VARS"               # OVMF değişkenleri yazılabilir
    # QEMU'nun sanal FAT sürücüsü: build/x86_64/esp klasörünü FAT diski gibi gösterir.
    # Disk imajı (dd) gerekmez. OVMF, EFI/BOOT/BOOTX64.EFI'yi bulup çalıştırır.
    -drive file=fat:rw:"$ESP",format=raw        # ESP klasörünü FAT sürücüsü olarak bağla
    -net none        # Ağdan (PXE) boot denemesini kapat, açılış hızlansın
)

if [ "${1:-}" != "--test" ]; then
    # Pencereli mod. Seri port çıktısı (OVMF konsolu yansıtır) terminale gelir.
    exec qemu-system-x86_64 "${QEMU_ARGS[@]}" -serial stdio
fi

# ---------------- Headless test modu ----------------
SERIAL_LOG=$BUILD/serial.log
SCREEN=$BUILD/screen.png
TIMEOUT=${TIMEOUT:-120}   # TCG yavaş olabilir; saniye
rm -f "$SERIAL_LOG" "$SCREEN"

# QEMU monitörünü stdin'den besleyebilmek için bir dosya tanımlayıcısına (fd 3)
# bağlıyoruz; komutları istediğimiz anda gönderebiliriz.
exec 3> >(exec qemu-system-x86_64 "${QEMU_ARGS[@]}" -display none \
            -serial file:"$SERIAL_LOG" -monitor stdio > "$BUILD/monitor.log" 2>&1)

echo "QEMU başlatıldı (accel=$ACCEL), '$EXPECTED' bekleniyor (en fazla ${TIMEOUT}s)..."
found=0
for ((i = 0; i < TIMEOUT; i++)); do
    if [ -f "$SERIAL_LOG" ] && grep -aq "$EXPECTED" "$SERIAL_LOG"; then found=1; break; fi
    sleep 1
done

if [ $found -eq 1 ]; then
    sleep 2   # Framebuffer'ın güncellenmesi için kısa bir pay
    echo "screendump $SCREEN -f png" >&3
    sleep 2
fi
echo "quit" >&3
exec 3>&-
sleep 1

if [ $found -eq 1 ]; then
    echo "BAŞARILI: '$EXPECTED' seri port logunda görüldü (${i}s). Ekran görüntüsü: $SCREEN"
    exit 0
else
    echo "BAŞARISIZ: ${TIMEOUT}s içinde yazı görülmedi. Seri log son satırlar:"
    tail -c 2000 "$SERIAL_LOG" 2>/dev/null || true
    exit 1
fi
