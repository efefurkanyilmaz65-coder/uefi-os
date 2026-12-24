# Normal, Shift ve AltGr ile üretilen Türkçe Q olayları.
(
    send_line "yolculuk"
    expect_log "Yolculuk açıldı" || exit 1
    send_key semicolon
    send_key shift-apostrophe
    send_key bracket_left
    send_key alt_r-q
    send_key esc
    expect_log "Yolculuk: 27 → ş → U+015F → C5 9F" &&
        expect_log "Yolculuk: 28 → İ → U+0130 → C4 B0" &&
        expect_log "Yolculuk: 1A → ğ → U+011F → C4 9F" &&
        expect_log "Yolculuk: 10 → @ → U+0040 → 40" &&
        expect_log "Yolculuk kapatıldı"
)
