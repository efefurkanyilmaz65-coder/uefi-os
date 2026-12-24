# UTF-8 metin, bölge bilgisi ve bellekte olmayan bir bayt dizisi.
(
    send_line "ara güğ"
    expect_log "Aranan metin: güğ" &&
        expect_log "Toplam eşleşme:" &&
        expect_log "Taranan:" || exit 1

    # Türkçe Q'da eksi tuşu ABD yerleşimindeki equal konumunda.
    send_key a
    send_key r
    send_key a
    send_key spc
    send_key equal
    send_key x
    send_key spc
    for key in a 7 9 1 f 0 5 2 b 3 4 e a 8 6 e; do
        send_key "$key"
    done
    send_key ret
    expect_log "Eşleşme bulunamadı." || exit 1

    summary=$(tr -d '\r' < "$SERIAL_LOG" | awk '/^Taranan: [1-9][0-9]* bayt, süre: [0-9]+ ms$/ { count++ } END { print count+0 }')
    [[ $summary -ge 2 ]]
)
