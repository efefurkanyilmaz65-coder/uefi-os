# Menüden bir yazı komutu ve bir tam ekran gösterim aç, menüye geri dön, sonra çık.
(
    send_line "menü"
    expect_log "Menü açıldı" || exit 1
    sleep 1
    send_key left; send_key ret                     # Son sütun (SİSTEM), ilk satır: mem
    expect_log "Menüye dönmek için bir tuşa basın." || exit 1
    send_key spc
    expect_log "Menüye dönüldü." || exit 1
    sleep 1
    for key in left left; do send_key $key; done    # DONANIM sütunu: yolculuk
    send_key ret
    sleep 1; send_key esc; sleep 1; send_key esc
    expect_log "Menü kapatıldı." || exit 1
    # Yolculuk menüden açılıp kapanmış olmalı (menünün yazdığı komut satırı).
    expect_log "> yolculuk" || exit 1
    send_line "echo menüden çıkıldı"
    sleep 1
    tr -d '\r' < "$SERIAL_LOG" | grep -aqFx "menüden çıkıldı"
)
