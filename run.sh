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

# Ses: PC hoparlörü (piyano komutu). QEMU hoparlörün sesini bir ses sürücüsüne
# vermezse piyano sessiz çalışır. WSL2'de WSLg bir PulseAudio sunucusu sağlar
# (PULSE_SERVER). SES=yok ile kapatılır, SES=alsa / SES=sdl ile başka sürücü denenir.
# Testte (make test) ses hep kapalı.
SES=${SES:-otomatik}
if [ "${1:-}" = "--test" ]; then SES=yok; fi
if [ "$SES" = otomatik ]; then
    if [ -n "${PULSE_SERVER:-}" ] || [ -S "${XDG_RUNTIME_DIR:-/nonexistent}/pulse/native" ]; then
        SES=pa
    else
        SES=yok
    fi
fi
MACHINE=q35
AUDIO_ARGS=()
if [ "$SES" != yok ]; then
    MACHINE="q35,pcspk-audiodev=ses"          # Hoparlörü "ses" adlı ses çıkışına bağla
[ "$SES" = pa ] && SES="pa,out.latency=20000,out.buffer-length=20000,timer-period=2000"  # WSLg ses gecikmesini azaltir
    AUDIO_ARGS=(-audiodev "$SES,id=ses")
fi

# Ses kartı (konuş komutu): hoparlörden ayrı, sanal bir AC'97 kartı. Konuşma kesilmesin
# diye gecikme ayarı piyanodaki kadar kısa tutulmaz. Testte ses bir dosyaya yazılır.
if [ "${1:-}" = "--test" ]; then
    mkdir -p "$BUILD"
    AUDIO_ARGS=(-audiodev "wav,id=kart,path=$BUILD/ses.wav,out.frequency=48000" -device AC97,audiodev=kart)
elif [ "$SES" != yok ]; then
    AUDIO_ARGS+=(-audiodev "${SES%%,*},id=kart" -device AC97,audiodev=kart)
fi

# Sanal bilgisayarın çekirdek sayısı (çekirdekler komutu). CORES=8 ./run.sh ile değişir.
CORES=${CORES:-4}

QEMU_ARGS=(
    -smp "$CORES"
    -machine "$MACHINE" -accel "$ACCEL" -m 256M  # Q35 anakart modeli, 256 MB RAM
    # pflash: OVMF'yi gerçek bir anakarttaki flash çipi gibi bağla.
    -drive if=pflash,format=raw,unit=0,readonly=on,file="$OVMF_CODE"   # OVMF kodu salt okunur
    -drive if=pflash,format=raw,unit=1,file="$OVMF_VARS"               # OVMF değişkenleri yazılabilir
    # QEMU'nun sanal FAT sürücüsü: build/x86_64/esp klasörünü FAT diski gibi gösterir.
    # Disk imajı (dd) gerekmez. OVMF, EFI/BOOT/BOOTX64.EFI'yi bulup çalıştırır.
    -drive file=fat:rw:"$ESP",format=raw        # ESP klasörünü FAT sürücüsü olarak bağla
    -net none        # Ağdan (PXE) boot denemesini kapat, açılış hızlansın
)
QEMU_ARGS+=("${AUDIO_ARGS[@]}")

if [ "${1:-}" != "--test" ]; then
    # Pencereli mod. Seri port çıktısı (OVMF konsolu yansıtır) terminale gelir.
    echo "Ses (PC hoparlörü): $SES"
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

# ---------------- Otomatik klavye testi (#23) ----------------
# QEMU monitörünün sendkey komutuyla pangramı tuş tuş yazdırır ve seri logda
# aynı cümlenin çıkıp çıkmadığına bakar. Tablodaki bir hata (ör. i ile ı'nın
# yer değiştirmesi) gözle kaçabilir; bu test her çalıştırmada yakalar.
#
# QEMU tuşları ABD klavyesindeki YERİYLE adlandırır. Türkçe harf, aynı yerdeki
# ABD tuşunun adıyla gönderilir (ş = semicolon, i = apostrophe, ı = i ...).
PANGRAM="Pijamalı hasta yağız şoföre çabucak güvendi"
KBD_READY="Satır düzenleyici (Türkçe Q)"  # kernel/core/main.c'nin yazdığı satır
KBD_TIMEOUT=${KBD_TIMEOUT:-30}

# Bir harfin QEMU tuş adı. Büyük harf için "shift-" öneki eklenir.
tr_key() {
    case "$1" in
        " ") echo spc ;;
        ı) echo i ;;            I) echo shift-i ;;
        i) echo apostrophe ;;   İ) echo shift-apostrophe ;;
        ğ) echo bracket_left ;; Ğ) echo shift-bracket_left ;;
        ü) echo bracket_right ;; Ü) echo shift-bracket_right ;;
        ş) echo semicolon ;;    Ş) echo shift-semicolon ;;
        ö) echo comma ;;        Ö) echo shift-comma ;;
        ç) echo dot ;;          Ç) echo shift-dot ;;
        [a-z]) echo "$1" ;;
        [A-Z]) echo "shift-${1,,}" ;;
        *) return 1 ;;
    esac
}

send_key() {
    echo "sendkey $1" >&3
    sleep 0.15
}

send_line() {
    local line=$1 key i
    for ((i = 0; i < ${#line}; i++)); do
        key=$(tr_key "${line:i:1}") || { echo "Tuş adı bilinmiyor: '${line:i:1}'"; return 1; }
        send_key "$key"
    done
    send_key ret
}

# Seri logda bir satır görünene kadar bekler (tests/*.sh kullanır).
expect_log() {
    local k
    for ((k = 0; k < KBD_TIMEOUT; k++)); do
        if tr -d '\r' < "$SERIAL_LOG" | grep -aqF -- "$1"; then return 0; fi
        sleep 1
    done
    echo "Seri logda bulunamadı: $1"
    return 1
}

kbd_ok=0
rtc_ok=0
game_ok=0
extra_ok=1
if [ $found -eq 1 ]; then
    # Klavye döngüsü başlayana kadar bekle (bu satır gelmeden basılan tuşlar kaybolur).
    for ((k = 0; k < KBD_TIMEOUT; k++)); do
        awk -v m="$KBD_READY" 'f; index($0, m) { f = 1 }' "$SERIAL_LOG" | grep -aqFx '> ' && break
        sleep 1
    done
    sleep 1

    # Harfleri tek tek dolaşmak için UTF-8 yerel ayarı gerekli (ş, ğ 2 bayt).
    LC_ALL=C.UTF-8
    help_line="  help   help  "
    send_line "$PANGRAM"
    send_line ""
    send_line "  "
    send_line "$help_line"
    send_key up                # Geçmişte satır, ayrıştırılmadan önceki hâliyle kalmalı.
    send_key ret
    send_line "help help help"
    send_line "echo  merhaba  dünya"
    send_line "about"

    # Komut ve yanıtlar sırayla gelmeli. Boş ve yalnızca boşluk içeren
    # satırlar için bir sonraki istem dışında çıktı beklenmez.
    help_output="help - Kullanılabilir komutları gösterir."
    expected=$(printf '%s\n' \
        "> $PANGRAM" "Komut bulunamadı. help yazın." \
        "> " ">   " \
        "> $help_line" "$help_output" \
        "> $help_line" "$help_output" \
        "> help help help" "Kullanım: help [komut]" \
        "> echo  merhaba  dünya" "merhaba dünya" \
        "> about" "UEFI OS — 64 bit, sıfırdan yazılan bir işletim sistemi.")
    for ((k = 0; k < KBD_TIMEOUT; k++)); do
        output=$(awk -v m="$KBD_READY" 'f; index($0, m) { f = 1 }' "$SERIAL_LOG" | tr -d '\r')
        if [[ $output == *"$expected"* ]]; then
            kbd_ok=1; break
        fi
        sleep 1
    done

    # Tarih satırı komutun hemen ardından gelmeli. Help listesini ve hatalı
    # argüman uyarısını da aynı seri logda doğrula.
    send_line "help"
    send_line "tarih"
    send_line "tarih fazla"
    rtc_format='^[0-9]{2}\.[0-9]{2}\.[0-9]{4} [0-9]{2}:[0-9]{2}:[0-9]{2}$'
    rtc_help=$'\ntarih - Donanım saatinden tarih ve saati gösterir.\n'
    rtc_usage=$'\n> tarih fazla\nKullanım: tarih\n'
    for ((k = 0; k < KBD_TIMEOUT; k++)); do
        output=$(tr -d '\r' < "$SERIAL_LOG")
        rtc_date=$(awk '/^> tarih$/ { if (getline > 0) print; exit }' <<< "$output")
        if [[ $rtc_date =~ $rtc_format && $output == *"$rtc_help"*"$rtc_usage"* ]]; then
            rtc_ok=1; break
        fi
        sleep 1
    done

    # Oyun: komutla açılmalı, başlık ekranından oyuna geçmeli ve Esc ile
    # konsola dönmeli. Çıkışta seri porta özet satırı yazılır.
    if [ $kbd_ok -eq 1 ]; then
        send_line "oyun"
        sleep 2
        send_key ret
        sleep 1
        send_key esc
        for ((k = 0; k < KBD_TIMEOUT; k++)); do
            if grep -aqF "Böcek Avı kapatıldı" "$SERIAL_LOG"; then
                game_ok=1; break
            fi
            sleep 1
        done
    fi

    # Her özelliğin testi kendi dosyasında (tests/README.md): yeni test eklemek
    # için bu betiğe dokunmak gerekmez.
    if [ $game_ok -eq 1 ]; then
        for t in tests/*.sh; do
            [ -e "$t" ] || continue
            if . "$t"; then
                echo "BAŞARILI: $t"
            else
                echo "BAŞARISIZ: $t"; extra_ok=0
            fi
        done
    fi
fi

if [ $found -eq 1 ]; then
    sleep 2   # Framebuffer'ın güncellenmesi için kısa bir pay
    echo "screendump $SCREEN -f png" >&3
    sleep 2
fi
echo "quit" >&3
exec 3>&-
sleep 1

if [ $found -eq 1 ] && [ $kbd_ok -eq 1 ] && [ $rtc_ok -eq 1 ] && [ $game_ok -eq 1 ] && [ $extra_ok -eq 1 ]; then
    echo "BAŞARILI: '$EXPECTED' seri port logunda görüldü (${i}s). Ekran görüntüsü: $SCREEN"
    echo "BAŞARILI: klavye testi, '$PANGRAM' doğru yazıldı."
    echo "BAŞARILI: komut ayrıştırma, bilinmeyen komut, geçmiş, help, echo ve about testleri."
    echo "BAŞARILI: tarih, help listesi ve argüman uyarısı ($rtc_date)."
    echo "BAŞARILI: oyun komutu açıldı, oyuna geçildi ve Esc ile konsola dönüldü."
    exit 0
elif [ $found -eq 1 ]; then
    echo "BAŞARISIZ: klavye, komut veya oyun testi (klavye/shell=$kbd_ok, tarih=$rtc_ok, oyun=$game_ok, tests/=$extra_ok)."
    awk -v m="$KBD_READY" 'f; index($0, m) { f = 1 }' "$SERIAL_LOG" | tail -c 2000
    exit 1
else
    echo "BAŞARISIZ: ${TIMEOUT}s içinde yazı görülmedi. Seri log son satırlar:"
    tail -c 2000 "$SERIAL_LOG" 2>/dev/null || true
    exit 1
fi
