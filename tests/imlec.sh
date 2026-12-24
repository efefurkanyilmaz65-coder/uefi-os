# İmleç yarım saniyede bir yanıp sönmeli ve yalnızca tek bir hücreyi değiştirmeli.
(
    shot() { echo "screendump $PWD/$BUILD/imlec$1.ppm" >&3; sleep 0.25; }
    differ() { cmp -l "$BUILD/imlec$1.ppm" "$BUILD/imlec$2.ppm" | wc -l; }
    cell=$((8 * 16 * 3))        # Bir hücre: 8x16 piksel, piksel başına 3 bayt

    # Ekranı kaydır, sonra yaz-sil: iz kalırsa aşağıdaki kareler tutmaz.
    send_line "help"
    send_line "clear"
    sleep 0.3
    for i in 0 1 2 3 4 5 6 7; do shot $i; done
    changes=0
    for i in 1 2 3 4 5 6 7; do
        n=$(differ $((i - 1)) $i)
        if [ "$n" -gt "$cell" ]; then echo "İmleç dışında $n bayt değişti"; exit 1; fi
        if [ "$n" -gt 0 ]; then changes=$((changes + 1)); fi
    done
    # 8 kare yaklaşık 2 saniye sürer: 4 değişim beklenir.
    if [ $changes -lt 2 ] || [ $changes -gt 6 ]; then
        echo "İmleç $changes kez değişti"; exit 1
    fi

    # Yaz, sil, geri gel: sonunda ekran başlangıçtaki iki hâlden biriyle aynı olmalı.
    for key in a b c left left backspace delete right right backspace backspace; do send_key $key; done
    sleep 0.3; shot 8
    for i in 0 1 2 3 4 5 6 7; do
        if [ "$(differ $i 8)" -eq 0 ]; then rm -f "$BUILD"/imlec*.ppm; exit 0; fi
    done
    echo "Yazıp silince ekranda iz kaldı"; exit 1
)
