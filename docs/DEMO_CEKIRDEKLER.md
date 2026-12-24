# çekirdekler: uyuyan işlemcileri uyandır

**Ne görüyoruz?**
1. "Bu bilgisayarda 4 çekirdek var, 3 tanesi uyuyor." Hepsi tek tek uyandırılır; kaç
   mikrosaniyede uyandığı yazar.
2. **Yarış:** Aynı fraktal önce 1, sonra 2, sonra 4 çekirdekle çizilir. Her karo onu çizen
   çekirdeğin renginde. Altta süre ve hızlanma.
3. **Sürpriz, uçuş:** Bütün çekirdekler fraktalın içine 260 bin kata kadar yakınlaşan bir animasyon
   çizer. Sol/sağ okla çekirdek azaltıp artır: akıcılık gözünün önünde değişir.

**Nasıl çalışıyor?**
- `kernel/lib/acpi.c`: RSDP → XSDT → MADT tablolarından çekirdek listesi.
- `arch/x86_64/cpu/smp.c`: Yerel APIC ile INIT, sonra SIPI kesmesi gönderilir.
- `arch/x86_64/cpu/ap_start.asm`: Uyanan çekirdek 16 bit kipte, ilk 1 MiB'ta başlar. Sayfa
  tablolarını, GDT'yi yükler ve tek hamlede 64 bit moda geçer.
- Karo sırası **atomik** artırılır: iki çekirdek aynı karoyu alamaz.
- Her çekirdeğin kendi yığını var. `kprintf` ve klavye yalnızca ana çekirdeğe ait.
- Çıkınca çekirdekler yeniden uyutulur; `zaman` kayıtlarıyla bu yüzden çakışmaz.

**Ölçüm (QEMU, yazılım emülasyonu, 4 çekirdek):** 363 ms → 189 ms → 99 ms, yani 3,7 kat.
Ortamın adı ekranda yazar; gerçek bilgisayarda sayılar farklı çıkacaktır.
Çekirdek sayısını değiştirmek için: `CORES=8 make run`.

**Neden tam 4 kat değil?** Son karolar bitene kadar bazı çekirdekler bekler ve hepsi
aynı ekran belleğine yazar (Amdahl yasası).

**Hocaya:** "İşlemcinin diğer çekirdeklerini hiçbir işletim sistemi yardımı olmadan kendimiz
başlattık; 16 bitten 64 bite kendi kodumuzla geçiyorlar."
