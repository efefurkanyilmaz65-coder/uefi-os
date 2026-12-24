# Adım 5: Donanım kesmeleri (E4-E7)

Bu adımdan sonra çekirdek aygıtlara "bir şey var mı?" diye sormuyor; aygıt haber veriyor.

## E4: PIC (8259) ve IRQ dağıtıcı

**Ne yaptık?** `arch/x86_64/drivers/pic.c`. İki 8259 yongasını yeniden kurduk: IRQ 0-15
artık vektör 32-47'ye geliyor. Başlangıçta bütün hatlar kapalı; sürücü hazır olunca
`irq_register(n, fonk)` ve `irq_unmask(n)` ile kendi hattını açıyor.

**Nasıl çalışıyor?** Aygıt → PIC → (yerel APIC) → IDT → `isr.asm` → `interrupt_dispatch`
→ `irq_dispatch` → sürücünün fonksiyonu → EOI.

- **Neden 32?** 0-31 işlemcinin istisnaları. PIC'in eski ayarında zamanlayıcı 8'e, yani
  "çift hata"nın üstüne düşer.
- **EOI:** "bitirdim" baytı. Gitmezse PIC o hattan bir daha kesme göndermez.
- **Sahte kesme:** Hat, işlemci sormadan düşerse PIC numara olarak 7 ya da 15 der.
  PIC'in ISR register'ında bit yoksa yok sayıyoruz. Sahte IRQ15'te ana PIC'e yine EOI gerekir.
- **Yerel APIC:** Bellenim (OVMF) onu açık ve zamanlayıcısı çalışır bırakabiliyor.
  Zamanlayıcısını kapatıp LINT0'ı "PIC'ten geleni geçir" kipine alıyoruz.

**Nasıl sınanıyor?** Açılıştaki selftest `int` komutuyla vektör 37, 39 ve 47'yi çağırır:
ilki kayıtlı fonksiyona ulaşmalı, sahte olan 39 ve 47 yok sayılmalı.

**Hocaya:** "İşlemciye gelen hatları kendimiz numaraladık; aygıt kesmesi ile işlemci
hatası artık birbirine karışmıyor."
