# röntgen: RAM'i canlı görüntü olarak izle

**Tuşlar:** harf yaz · oklar gez · `+`/`-` yaklaş · Tab sonraki durak · Enter bayt/bit · Esc çık

**Ne görüyoruz?** Her kare bellekten o anda okunan bir bayt. Renk bölgenin türü, parlaklık
baytın değeri. Bir önceki karede farklı olan baytlar beyaz parlar.

**Duraklar (Tab):** çekirdeğin tamamı → font (bit görünümü) → kendi değişkenlerimiz →
ayna (ekrana gönderdiğimiz resmin bellekteki hâli; resim kendini gösterir).

**Nasıl çalışıyor?** `kernel/demo/rontgen.c`

- `boot_info` haritasında RAM olan (Usable, Kernel, Boot reclaimable) adresler okunur.
  Aygıt (MMIO) ve Reserved adreslerine dokunulmaz, koyu gri görünür.
- Ek güvenlik: `arch_address_mapped` sayfa tablosunda adresin gerçekten var olduğuna bakar.
- İmleç koddaysa `ksym` ile fonksiyonun adı yazılır.

**Sürpriz:** Font durağında harfler ham belleğin içinden görünür, çünkü bir harf 16 bayt ve
her bit bir piksel. Boşluk imleçteki baytı ters çevirir: o harf **ekranın her yerinde**
anında değişir, başlıklarda bile. Çıkınca font eski hâline döner.

**Gösterim sırası:** `röntgen` → adını yaz → Tab, Tab (font) → Boşluk, aşağı, Boşluk.

**Test:** `tests/rontgen.sh` "efe" yazar, çekirdeğin söylediği adresi QEMU'nun monitöründen
**dışarıdan** okur ve baytların `65 66 65` olduğunu doğrular.

**Hocaya (06.11 sorusunun cevabı):** "Evet, kendi C fonksiyonumuzla belleğin içine
bakabiliyoruz. Yalnızca listelemiyoruz, belleğin kendisini canlı gösteriyoruz."
