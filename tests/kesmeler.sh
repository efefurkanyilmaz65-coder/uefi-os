# Tuşlar IRQ1 ile mi geliyor? Her tuş iki bayt üretir: basma ve bırakma.
(
    kbd_irqs() { tr -d '\r' < "$SERIAL_LOG" | awk '/^IRQ  1: / { v=$3 } END { print v+0 }'; }
    send_line "kesmeler"
    expect_log "(klavye)" || exit 1
    first=$(kbd_irqs)
    send_line "kesmeler"
    sleep 1
    # "kesmeler" 8 harf + Enter = 9 tuş, 18 bayt. İlk sayımda Enter'ın bırakma baytı
    # henüz gelmemiş, ikincide de öyle: fark tam 18.
    diff=$(($(kbd_irqs) - first))
    if [ $diff -lt 17 ] || [ $diff -gt 19 ]; then
        echo "9 tuş için 18 kesme beklenirken $diff geldi"; exit 1
    fi
)
