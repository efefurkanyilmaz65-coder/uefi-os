# Kaydet, ortalığı değiştir, geri dön: ekran, geçmiş ve sayaçlar eski hâlinde olmalı.
(
    shot() { echo "screendump $PWD/$BUILD/zaman$1.ppm" >&3; sleep 0.4; }
    trips() { grep -ac "Geçmişe dönüldü: kayıt 1" "$SERIAL_LOG"; }
    wait_trip() { local k; for ((k = 0; k < 20; k++)); do [ "$(trips)" -ge "$1" ] && return 0; sleep 0.5; done
                  echo "$1. dönüş olmadı"; return 1; }

    send_line "zaman geri"
    expect_log "Henüz kayıt yok" || exit 1
    send_line "clear"
    send_line "zaman kaydet"
    expect_log "Kayıt 1 alındı" || exit 1
    sleep 0.3; shot 1

    for n in 1 2; do
        send_line "color kırmızı"
        send_line "echo gelecek"
        send_line "clear"
        send_line "zaman geri"
        wait_trip $n || exit 1
        sleep 0.5; shot 2
        # İlk satır ("> zaman kaydet") kayıttaki renk ve yazıyla aynı olmalı.
        if ! cmp -s -n $((1280 * 16 * 3)) "$BUILD/zaman1.ppm" "$BUILD/zaman2.ppm"; then
            echo "Dönüşte ekran kayıttakiyle aynı değil"; exit 1
        fi
        # Geçmişin son komutu "zaman geri" değil "zaman kaydet" olmalı. Çalıştırma, sil.
        send_key up
        for ((i = 0; i < 12; i++)); do send_key backspace; done
        tail -c 200 "$SERIAL_LOG" | grep -aq "> zaman kaydet" || { echo "Komut geçmişi dönmedi"; exit 1; }
    done

    # Çekirdeğin saati geriye gitmiş olmalı: "14.20 → 3.10 s"
    tr -d '\r' < "$SERIAL_LOG" | sed -n 's/.*Çekirdeğin saati \([0-9.]*\) → \([0-9.]*\) s\./\1 \2/p' |
        awk '{ n++; if ($1 <= $2) bad = 1 } END { exit !(n == 2 && !bad) }' ||
        { echo "Çekirdeğin saati geri gitmedi"; exit 1; }

    send_line "zaman"       # Koridor açılıp Esc ile kapanmalı
    sleep 1.5; send_key up; sleep 0.6; send_key esc; sleep 1
    send_line "echo koridordan çıkıldı"
    rm -f "$BUILD"/zaman?.ppm
    tr -d '\r' < "$SERIAL_LOG" | grep -aqFx "koridordan çıkıldı"
)
