# ölümsüz: çökmeyen çekirdek

**Ne görüyoruz?** Kalp monitörü atıyor. Çekirdeğe sırayla üç ölümcül hata yaptırılıyor:
sıfıra bölme, olmayan adrese yazma, geçersiz komut. Çizgi düzleşiyor, kırmızı rapor çıkıyor,
sonra çekirdek diriliyor: "3 KEZ ÖLDÜM, HÂLÂ BURADAYIM".

**Tuşlar:** `1`-`4` istediğin hata · **`B` bin kez öl** (sürpriz) · Esc çık

**Nasıl çalışıyor?** `arch/x86_64/cpu/recover.c` ve `recover.asm`

1. `recover_try(fn)` önce yığının yerini saklar, sonra `fn`'i çağırır.
2. Hata olunca işlemci "nereye döneceğini" yığına yazar. Biz o adresi **değiştiriyoruz**.
3. `iretq` işlemciyi hatalı komuta değil kurtarma noktasına götürür.

- Kurtarma noktası yoksa hiçbir şey değişmez: `crash` eskisi gibi raporlayıp durur.
- Çift hata, NMI ve makine denetimi kurtarılmaz; o noktada yığın ya da donanım bozuktur.
- Giriş ve dönüş assembly ile yazıldı, çünkü GCC "bu fonksiyon geri dönmez" deyip kurtarma
  dalını silebiliyor.

**Sayılar gerçek mi?** Kalp her 100 zamanlayıcı kesmesinde bir atar. Rapordaki adres, hata
kodu ve CR2 işlemciden gelir. "Saniyede kaç ölüm" yalnızca ölüp dirilme süresinden
hesaplanır (QEMU'da yaklaşık 600 bin). Kırmızı ekran yavaş gösterimdir; ekranda da yazar.

**Hocaya:** "Hata olunca donmak yerine nedenini raporlayıp çalışmaya devam ediyoruz.
Windows'un çöken programı kapatıp yoluna devam etmesinin temeli bu."
