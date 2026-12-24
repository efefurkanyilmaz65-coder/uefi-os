# Yazılan kelime gerçekten söylenen adreste mi? RAM'i QEMU monitöründen, dışarıdan oku.
(
    send_line "röntgen"
    expect_log "Röntgen açıldı" || exit 1
    sleep 1.5
    for key in e f e; do send_key $key; done
    expect_log '"efe"' || exit 1
    addr=$(tr -d '\r' < "$SERIAL_LOG" | sed -n 's/^Röntgen: \(0x[0-9a-f]*\) adresinde "efe"$/\1/p' | tail -1)
    echo "xp /4xb $addr" >&3
    sleep 0.5
    for key in tab tab tab tab esc; do send_key $key; sleep 1; done
    expect_log "Röntgen kapatıldı" || exit 1
    # e f e \0 = 65 66 65 00
    grep -aqE "0x65 0x66 0x65 0x00" "$BUILD/monitor.log" ||
        { echo "$addr adresinde kelime yok"; tail -3 "$BUILD/monitor.log"; exit 1; }
)
