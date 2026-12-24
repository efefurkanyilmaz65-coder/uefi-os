# Çekirdek kodu yağmuru

Shell'de **yağmur** yazın. Sütunlardaki onaltılık sayılar çalışan çekirdeğin yürütülebilir kod bölümünden gelir.

Boşlukla görüntüyü dondurun. Sol ve sağ oklar incelenen sütunu seçer. Alt satırda adres, en yakın fonksiyon adı, fonksiyon başlangıcına göre ofset ve sekiz bayta kadar makine kodu görünür. Esc shell'e döndürür.

Otomatik QEMU testi, dondurulan örneğin seri günlüğündeki adresini ve baytlarını objdump'ın aynı ELF dosyasından okuduğu değerlerle karşılaştırır.
