# Tek adım: her komut sayıldı mı, fonksiyon sırası doğru mu, sonra sistem normal mi?
(
    send_line "ağırçekim"
    expect_log "Ağırçekim: " || exit 1
    line=$(tr -d '\r' < "$SERIAL_LOG" | grep -a "^Ağırçekim: " | head -1)
    # Yavaş izlemedeki komut sayısı, sessiz sayımla aynı olmalı.
    read -r steps counted <<< "$(sed -n 's/^Ağırçekim: \([0-9]*\) komut (sayım \([0-9]*\)).*/\1 \2/p' <<< "$line")"
    [ "$steps" -gt 500 ] && [ "$steps" -eq "$counted" ] || { echo "Komut sayısı tutmadı: $line"; exit 1; }
    [[ $line == *"sıra: draw_letter > font_glyph_index"*"font_glyph_bitmap > put_pixel"* ]] ||
        { echo "Fonksiyon sırası yanlış: $line"; exit 1; }
    send_key a; sleep 1; send_key spc; send_key spc; sleep 0.5
    send_key esc
    expect_log "İşlemci yeniden tam hızda." || exit 1
    send_line "echo hızlıyım"
    sleep 1
    tr -d '\r' < "$SERIAL_LOG" | grep -aqFx "hızlıyım"
)
