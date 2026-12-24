# Saat iki farklı saniye göstermeli ve Esc ile komut satırına dönmeli.
(
    send_line "saat"
    expect_log "Saat açıldı" && expect_log "Saat: " || exit 1
    first=$(tr -d '\r' < "$SERIAL_LOG" | awk '/^Saat: / { print; exit }')
    sleep 2
    send_key esc
    last=$(tr -d '\r' < "$SERIAL_LOG" | awk '/^Saat: / { row=$0 } END { print row }')
    if [[ -z $first || $first == "$last" ]]; then
        echo "Saatin saniyesi ilerlemedi."
        exit 1
    fi
    expect_log "Saat kapatıldı"
)
