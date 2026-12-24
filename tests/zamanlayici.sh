# PIT: tikler gerçek saatle aynı hızda mı, 1000 ms'lik uyku yaklaşık 1 saniye mi?
(
    uptime_ms() {   # Son uptime çıktısı, milisaniye
        tr -d '\r' < "$SERIAL_LOG" | awk '/^Çalışma süresi: / { v=$3 } END { sub(/\./, "", v); print v+0 }'
    }
    send_line "uptime"
    expect_log "Çalışma süresi:" || exit 1
    sleep 1; first=$(uptime_ms); t0=$(date +%s%3N)
    sleep 3
    t1=$(date +%s%3N); send_line "uptime"
    sleep 1; second=$(uptime_ms)
    # İki yazımın arasında 1 + 3 sn bekleme ve tuş basma payı var.
    diff=$((second - first)) real=$((t1 - t0 + 1000))
    if [ $((diff - real)) -lt -500 ] || [ $((diff - real)) -gt 2500 ]; then
        echo "uptime farkı $diff ms, gerçek saat en az $real ms"; exit 1
    fi

    for key in b e k l e spc 1 0 0 0 ret; do send_key "$key"; done
    expect_log "İstenen: 1000 ms" || exit 1
    measured=$(tr -d '\r' < "$SERIAL_LOG" | awk '/^İstenen: 1000 ms/ { print $5; exit }')
    if [ "$measured" -lt 995 ] || [ "$measured" -gt 1150 ]; then
        echo "1000 ms yerine $measured ms uyudu"; exit 1
    fi
)
