# Üç farklı ölümcül hatadan ve 1000 ölümden sonra komut satırı çalışıyor mu?
(
    send_line "ölümsüz"
    expect_log "Ölüm 1: #DE" && expect_log "Ölüm 2: #PF" && expect_log "Ölüm 3: #UD" || exit 1
    sleep 4
    send_key b
    expect_log "1000 ÖLÜM: SANİYEDE" || exit 1
    sleep 1
    send_key esc
    expect_log "1003 kez öldüm, hâlâ buradayım." || exit 1
    send_line "echo diriyim"
    sleep 1
    tr -d '\r' < "$SERIAL_LOG" | grep -aqFx "diriyim"
)
