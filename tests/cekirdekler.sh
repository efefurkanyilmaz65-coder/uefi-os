# Bütün çekirdekler uyanıyor, aynı anda çiziyor ve iş hızlanıyor mu? İki kez dene:
# yeniden uyutulan çekirdekler tekrar uyanabilmeli.
(
    result() { tr -d '\r' < "$SERIAL_LOG" | grep -a "^Çekirdekler: $1 ile " | tail -1; }
    for round in 1 2; do
        send_line "çekirdekler"
        expect_log "Bu bilgisayarda $CORES çekirdek var. APIC numaraları: 0 1" || exit 1
        for ((k = 0; k < 40; k++)); do
            [ "$(grep -ac "^Çekirdekler: $CORES ile " "$SERIAL_LOG")" -ge $round ] && break; sleep 0.5
        done
        sleep 2
        send_key left           # Uçuşta çekirdek azalt, sonra çık
        sleep 0.5
        send_key esc
        for ((k = 0; k < 20; k++)); do
            [ "$(grep -ac "$((CORES - 1)) çekirdek uyandırıldı ve yeniden uyutuldu" "$SERIAL_LOG")" -ge $round ] && break
            sleep 0.5
        done
        [ $k -lt 20 ] || { echo "$round. turda çekirdekler uyanmadı ya da uyumadı"; exit 1; }
    done

    one=$(result 1 | awk '{ print $4 }') all=$(result "$CORES" | awk '{ print $4 }')
    # Sondaki karo sayılarının hepsi sıfırdan büyük olmalı: her çekirdek iş yaptı.
    result "$CORES" | sed 's/.*karolar: //' | awk -v n="$CORES" '{ for (i = 1; i <= NF; i++) if ($i == 0) exit 1; exit NF != n }' ||
        { echo "Boşta kalan çekirdek var: $(result "$CORES")"; exit 1; }
    [ "$all" -lt "$one" ] || { echo "Hızlanma yok: 1 çekirdek $one us, $CORES çekirdek $all us"; exit 1; }
)
