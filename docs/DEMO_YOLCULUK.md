# Bir tuşun klavyeden piksele yolculuğu

QEMU'da shell'e **yolculuk** yazın ve bir karakter tuşuna basın. Örneğin Türkçe Q düzenindeki **ş**, PS/2 kodu 27'den U+015F kod noktasına ve C5 9F UTF-8 baytlarına dönüşür. Ekran PSF glifinin satırlarını onaltılık gösterir ve glifi büyük piksellerle çizer. Yeni bir tuş gösterimi baştan başlatır. Esc shell'e döndürür.

Ham kod, klavye çözücüsünün ürettiği olaydan gelir. Demo aynı olayı kullanır ve kuyruğa tuşu ikinci kez eklemez.

**Test:** `make test`, ş, İ, ğ ve @ için ham kodu, Unicode kod noktasını ve UTF-8 baytlarını doğrular.
