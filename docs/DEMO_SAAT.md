# Canlı CMOS saati

QEMU'da shell'e **saat** yazın. Ekrana analog saat, sayısal saat ve Türkçe tarih gelir. Esc komut satırına döndürür.

Saat, mevcut CMOS sürücüsünden okunur. İbreler kayan nokta kullanmadan sinüs tablosuyla çizilir. Saniye değişiminin arasında TSC sayacı ibreyi ilerletir. Köşedeki onaltılık değerler aynı okumadan gelen ham yıl, ay, gün, saat, dakika, saniye ve durum B yazmaçlarıdır. Sayısal saat, sürücünün çözdüğü değerleri kullanır.

QEMU varsayılan olarak UTC gösterir. İstanbul'un saati UTC'den üç saat ileridedir. Komut, RTC verisine saat dilimi düzeltmesi uygulamaz.

**Test:** `make test`, saniyenin ilerlediğini ve Esc ile shell'e dönüldüğünü seri günlükten kontrol eder.
