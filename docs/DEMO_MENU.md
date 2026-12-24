# menü: bütün gösterimler tek ekranda

**Ne görüyoruz?** `menü` (ya da `menu`) yazınca beş sütunlu tam ekran bir menü açılır: İşlemci,
Bellek, Donanım, Müzik ve Oyun, Sistem. Oklarla gezilir, Enter açar, Esc çıkar. Alttaki kutu
seçilen satırın ne yaptığını ve **hangi donanıma dokunduğunu** yazar. Gösterimden çıkınca
menüye dönülür.

**Nasıl çalışıyor?** (`kernel/demo/menu.c`)
- Menü yeni bir şey çalıştırmaz: satırdaki metni, klavyeden yazılmış gibi `shell_dispatch`'e verir.
- Komut satırında olmayan komutlar gizlidir. `hayalet` ve `gizliyazı` listede hazır; main'e
  girdikleri anda menüde kendiliğinden görünürler.
- Yazı basan komutlardan (ör. `mem`) sonra bir tuş beklenir ki sonuç okunabilsin.
- "Anı kaydet" menünün içindeyken de çalışır: geçmişe dönünce menü o andan devam eder,
  çünkü menünün hangi satırda olduğu da kaydedilen bellekte durur.

**Yeni satır eklemek:** `columns` tablosuna başlık, komut, açıklama ve donanım yazılır.

**Hocaya:** "Bu menüyü çizen bir işletim sistemi ya da pencere kütüphanesi yok. Her harfin her
pikselini kendi çekirdeğimiz ekran belleğine yazıyor."
