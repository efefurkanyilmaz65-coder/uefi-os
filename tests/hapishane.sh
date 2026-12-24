# Saldırılar engelleniyor, rastgele programlar çekirdeği bozmuyor mu?
# 13 = #GP, 14 = #PF, 32 = zamanlayıcı kesti. İlk saldırı engellenmese QEMU yeniden başlardı.
(
    send_line "hapishane"
    expect_log "Hapishane: Bilgisayarı yeniden başlat -> 13" || exit 1
    for ((k = 0; k < 30; k++)); do
        grep -aq "Sonsuz döngüye gir" "$SERIAL_LOG" && break; sleep 0.5
    done
    expect_log "Hapishane: Kesmeleri kapat -> 13" || exit 1
    expect_log "Hapishane: İşlemciyi durdur -> 13" || exit 1
    expect_log "Hapishane: Çekirdeğin koduna yaz -> 14" || exit 1
    expect_log "Hapishane: Sayfa tablolarını değiştir -> 13" || exit 1
    expect_log "Hapishane: Sonsuz döngüye gir -> 32" || exit 1
    sleep 5
    send_key esc
    expect_log "Çekirdek sapasağlam" || exit 1
    count=$(tr -d '\r' < "$SERIAL_LOG" | sed -n 's/^\([0-9]*\) rastgele program çalıştı.*/\1/p' | tail -1)
    [ "$count" -gt 500 ] || { echo "Yalnızca $count program çalıştı"; exit 1; }
    send_line "kesmeler"            # Komut satırı ve kesmeler hâlâ çalışıyor
    expect_log "IRQ  0: "
)
