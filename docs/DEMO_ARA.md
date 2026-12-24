# RAM'de metin arama

Shell'de **ara güğ** yazın. Çıktı ilk 20 eşleşmenin adresini, bellek bölgesi türünü ve eşleşmenin iki yanındaki en fazla sekizer baytı gösterir. Toplam eşleşme sayısı, taranan bayt miktarı ve ölçülen süre de görünür.

Komut, önyükleme haritasında Kullanılabilir, Çekirdek ve Önyükleyiciden Geri Kazanılabilir olarak işaretlenen RAM bölgelerini okur. Bir eşleşme ve çevresindeki baytlar aynı bölgenin sınırında kesilir. Yazdığınız metnin komut satırı ve geçmişteki kopyaları da RAM'de bulunabilir.

**ara -x a791f052b34ea86e** ile bir bayt dizisini onaltılık yazarak arayabilirsiniz. Girdi olarak yazılan onaltılık metin ile aranan baytlar farklıdır. Komut, kendi geçici çözümleme tamponunu sonuçların dışında tutar. QEMU testi hem Türkçe metin eşleşmesini hem de bulunamayan bir diziyi doğrular.
