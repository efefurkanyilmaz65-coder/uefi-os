# Kayıt ses kartından gerçekten çıkıyor mu? QEMU'nun ses.wav'a yazdığını dinle.
(
    send_line "konuş"
    expect_log "Konuş: ses kartı bulundu" || exit 1
    for ((k = 0; k < 60; k++)); do
        grep -aq "Konuş: kayıt bitti" "$SERIAL_LOG" && break; sleep 1
    done
    expect_log "Konuş: kayıt bitti" || exit 1
    send_key esc
    expect_log "Konuşma kapatıldı." || exit 1
    # Süre: kart hızında çalmalı (kayıttan en çok 1,5 sn uzun).
    tr -d '\r' < "$SERIAL_LOG" | awk '
        /^Konuş: ses kartı bulundu/ { want = $5 } /^Konuş: kayıt bitti/ { got = $4 }
        END { exit !(got >= want - 100 && got <= want + 1500) }' || { echo "Süre tutmuyor"; exit 1; }
    # Sessizlik değil: ortadaki 1 MB'ın sıfır olmayan baytlarını say.
    loud=$(tail -c +1000000 "$BUILD/ses.wav" | head -c 1000000 | tr -d '\0' | wc -c)
    [ "$loud" -gt 200000 ] || { echo "Ses kartından ses çıkmadı ($loud bayt)"; exit 1; }
)
