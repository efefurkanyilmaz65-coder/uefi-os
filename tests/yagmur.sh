# Dondurulan örneği çalışan ELF'in .text baytlarıyla karşılaştır.
(
    send_line "yağmur"
    expect_log "Yağmur açıldı" || exit 1
    sleep 1
    send_key spc
    expect_log "Yağmur örneği:" || exit 1
    sample=$(tr -d '\r' < "$SERIAL_LOG" | awk '/^Yağmur örneği: / {print $3, $4, $5; exit}')
    send_key esc
    expect_log "Yağmur kapatıldı" || exit 1

    read -r addr bytes symbol <<< "$sample"
    [[ $addr =~ ^[0-9a-f]+$ && $bytes =~ ^[0-9A-F]+$ && -n $symbol && $symbol != '?' ]] || exit 1
    length=$(printf '%s' "$bytes" | wc -c)
    end=$(printf '0x%x' "$((16#$addr + length / 2))")
    from_elf=$(objdump -s -j .text --start-address="0x$addr" --stop-address="$end" \
        "$BUILD/kernel.elf" | awk '/^ [0-9a-f]+ / { for (i=2; i<=5; i++) {
            if ($i !~ /^[0-9a-f]+$/ || length($i) % 2) break
            printf "%s", $i
        } }' | cut -c "1-$length")
    if [[ $from_elf != "$(printf '%s' "$bytes" | tr A-F a-f)" ]]; then
        echo "Yağmur: $addr adresindeki $bytes, objdump çıktısıyla eşleşmedi ($from_elf)."
        exit 1
    fi
)
