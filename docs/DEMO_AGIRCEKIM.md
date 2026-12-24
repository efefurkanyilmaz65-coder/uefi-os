# ağırçekim: işlemciyi komut komut izle

**Ne görüyoruz?** İşlemci tek bir harf (Ş) çiziyor, ama her komuttan sonra durduruluyor.
Solda çalışan komutlar: adres, gerçek makine kodu, adı ve **Türkçesi**. Ortada piksel piksel
oluşan harf. Sağda 16 register; son komutun değiştirdiği parlar. Altta her fonksiyon ayrı renkte.

**Tuşlar:** Boşluk tek komut (basılı tut: ak) · Enter kendi aksın/dur · bir harf: onu çiz · Esc çık

**Nasıl çalışıyor?** `arch/x86_64/cpu/step.c` ve `step.asm`

1. RFLAGS'taki **TF** biti 1 yapılır. İşlemci artık her komuttan sonra kendisi #DB (vektör 1) üretir.
2. Yığındaki kesme çerçevesinde durdurulan kodun bütün register'ları vardır; onları çizeriz.
3. `iretq` sıradaki komutu çalıştırır, sonra işlemci yine durur.
4. Bitince TF 0 yapılır ve sistem tam hızına döner.

- İstisnaya girerken işlemci TF'yi kendisi kapatır; ekranı çizen kodumuz izlenmez.
- Komutun uzunluğunu bir sonraki komutun adresinden buluyoruz. Atlama komutları için
  uzunluk işlem kodundan bellidir.
- Komut adları küçük bir tablodan gelir; tanımadığı komuta `?` yazar, uydurmaz.

**Sürpriz:** "X KAT YAVAŞ". Aynı harf önce normal hızda çizilip ölçülür (QEMU'da 1-2 µs),
sonra ağır çekimdeki süreyle karşılaştırılır: milyonlarca kat.

**Test:** Açılış testi tam 22 komutluk bir fonksiyonu sayar. `tests/agircekim.sh` komut
sayısını ve fonksiyon sırasını denetler.

**Hocaya:** "GDB'nin adım adım çalıştırması işlemcinin TF bitiyle olur; biz aynısını kendi
çekirdeğimizin içinde yaptık."
