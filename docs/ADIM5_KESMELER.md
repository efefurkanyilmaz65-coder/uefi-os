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

## E5: PIT zamanlayıcı (100 Hz)

**Ne yaptık?** `arch/x86_64/drivers/pit.c`. PIT'in 0. kanalı saniyede 100 kez IRQ0 üretiyor;
her kesmede `timer_tick()` sayacı bir artırıyor. Kesmeler ilk kez burada açılıyor (`sti`).

**Nasıl çalışıyor?** PIT saniyede 1.193.182 kez sayar. Bölen 11932 → 10 ms'de bir kesme.
`timer_sleep_ms` hedef tike kadar `hlt` ile uyur; işlemci beklerken boş dönmez.

- `uptime` artık gerçek süreyi yazıyor.
- `bekle 1000` uykuyu PIT ile yapar, süreyi işlemcinin ayrı sayacıyla (TSC) ölçer.
- Yeni bilgisayarlarda PIT kapalı olabilir. Tik gelmezse kesmeleri geri kapatıp
  yoklamaya dönüyoruz; yoksa `hlt` sonsuza kadar uyurdu.

**Hocaya:** "Çekirdeğin nabzı var: saniyede 100 kesme. Uyumak demek, kaçıncı nabızda
uyanacağını bilip o ana kadar işlemciyi durdurmak demek."

## E6: Yanıp sönen imleç

**Ne yaptık?** `kernel/console/fbcon.c`: `fbcon_cursor_show`, `fbcon_cursor_hide`,
`fbcon_cursor_blink`. Zamanlayıcı kesmesi 50 tikte bir (0,5 sn) imleci yakıp söndürüyor.

**Nasıl çalışıyor?** İmleç, altındaki hücrenin renkleri ters çevrilmiş hâli. Hücre
tablosuna yazılmıyor; silmek için hücreyi yeniden çizmek yetiyor.

- **Yarış sorunu:** Kesme, ana kod tam ekrana yazarken gelebilir. Ana kod yazmadan önce
  imleci gizliyor; gizliyken kesme ekrana dokunmuyor. Bu yüzden iz kalmıyor.
- İmleç yalnızca komut satırı girdi beklerken görünür; oyun ve gösterimlerin üstüne çıkmaz.

**Nasıl sınanıyor?** `tests/imlec.sh` art arda ekran görüntüsü alır: yalnızca tek bir
8x16 hücre değişmeli; yazıp silince ekran başlangıçtakiyle bayt bayt aynı olmalı.

**Hocaya:** "Yanıp sönmeyi ana program değil zamanlayıcı kesmesi yapıyor; program o
sırada uyuyor."

## E7: Klavye IRQ1 ile, yoklama kalktı

**Ne yaptık?** `ps2kbd.c`: 8042'nin ayar baytında IRQ1 açıldı. Tuşa basılınca kesme
fonksiyonu baytı okuyup `keyboard_push_scancode` ile kuyruğa koyuyor ve hemen dönüyor.

**Nasıl çalışıyor?** Ana döngü `arch_wait_for_interrupt()` (`hlt`) ile uyuyor. Tuş →
IRQ1 → kuyruk → uyanma → `keyboard_read_event` harfi çözüyor.

- Kesme içinde harf çözülmüyor: kesmeler kapalıyken az iş yapmak gerekir.
- Kuyrukta tek yazan (kesme) ve tek okuyan (ana döngü) var; kilit gerekmiyor.
- Ayar yapılırken IRQ1 kapatılıyor, yoksa klavyenin 0xFA cevabı tuş sanılırdı.
- `keyboard_poll()` yalnızca PIT'i çalışmayan bilgisayarda iş yapan yedek yol; olağan
  durumda klavye portuna hiç dokunmuyor. Eylem'in `keyboard.c` dosyası değişmedi.

**Nasıl sınanıyor?** `kesmeler` komutu hat başına kesme sayar; `tests/kesmeler.sh`
9 tuşun 18 kesme (basma + bırakma) ürettiğini doğrular.

**Hocaya:** "Eskiden kapıya gidip 'kimse var mı' diye bakıyorduk, artık zil var. Zil
çalana kadar işlemci uyuyor."
