# hapishane: rastgele baytları program diye çalıştır

**Ne görüyoruz?**
1. Altı saldırı programı: bilgisayarı yeniden başlat, kesmeleri kapat, işlemciyi durdur,
   çekirdeğin koduna yaz, sayfa tablolarını değiştir, sonsuz döngü. Hepsi engellenir.
2. Saniyede binlerce **rastgele** 64 baytlık program çalışır ve ölür. Duvardaki her kare bir
   program, rengi ölüm nedeni. Sağda bir tanesinin baytları ve işlemcinin onları hangi
   komutlar olarak anladığı görünür (kırmızı olan öldüren komut).

**Nasıl çalışıyor?** (`arch/x86_64/cpu/jail.c`)
- **Halka 3:** `iretq` ile kullanıcı kipine geçilir. `cli`, `hlt`, `out` orada #GP üretir.
- **Sayfa izinleri:** Çekirdeğin bütün satırlarında U (kullanıcı) biti 0. Program yalnızca
  kendi kod sayfasını (yazılamaz) ve yığınını (çalıştırılamaz) görür; gerisi #PF.
- **Zamanlayıcı:** Sonsuz döngüyü IRQ0 keser; ikinci kesmede program durdurulur.
- Kesme gelince işlemci programın yığınını kullanmaz, TSS'teki güvenilir yığına geçer.
- Çekirdeğin kod ve sabitlerinin sağlama toplamı her saniye baştakiyle karşılaştırılır.

**Ölçüm (QEMU, yazılım emülasyonu):** Saniyede yaklaşık 5000 program. Programların
yaklaşık %4'ü 64 baytın sonuna kadar yaşıyor, binde biri sonsuz döngüye giriyor.

**Hocaya:** "Windows'ta bir program çökünce bilgisayarın çökmemesinin nedeni bu üç
mekanizma. Bozuk olabilecek en kötü programı, yani rastgele baytları deneyerek gösterdik."
