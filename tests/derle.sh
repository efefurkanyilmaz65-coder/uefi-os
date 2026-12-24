# Yazılan formül derlenip çalışıyor mu? Beklenen değeri bash ayrıca hesaplar.
(
    send_line "derle"
    expect_log "Derle açıldı" || exit 1
    sleep 1
    for ((i = 0; i < 6; i++)); do send_key backspace; done
    # (x+3)*y-t : parantez shift-8/9, + shift-4, * minus tuşu, - equal tuşu
    for key in shift-8 x shift-4 3 shift-9 minus y equal t; do send_key $key; done
    expect_log "Derle: (x+3)*y-t -> f(10,6,2) = $(((10 + 3) * 6 - 2))" || exit 1
    send_key shift-7; send_key 0        # /0 : sıfıra bölme çökertmemeli
    expect_log "Derle: (x+3)*y-t/0 -> f(10,6,2) = 78" || exit 1
    for key in tab tab tab; do send_key $key; sleep 0.5; done
    send_key esc
    expect_log "Derle kapatıldı"
)
