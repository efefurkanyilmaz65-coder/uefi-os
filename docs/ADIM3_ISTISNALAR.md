# Aşama 5, Adım 3: İşlemci istisnalarını yakalamak ve çağrı yığını

**Tarih:** 02.12.2026
**Kim:** Efe (GitHub: [E1-E3] ve [E-ek] görevleri)
**Hedef:** Çekirdekte bir hata olduğunda sistemin sessizce donması ya da kendini
sıfırlaması yerine, hatanın ne olduğunu, hangi fonksiyonda olduğunu ve oraya hangi
çağrılarla gelindiğini ekrana yazması.

---

## 1. Ne değişti?

| Dosya | Durum | Ne yapıyor |
|---|---|---|
| `arch/x86_64/cpu/gdt.c` | **yeni** | Kendi GDT'miz (kod 0x08, veri 0x10) ve TSS (0x18); çift hata için ayrı yığın |
| `arch/x86_64/cpu/idt.c` | **yeni** | IDT: 32 işlemci istisnasının girdileri |
| `arch/x86_64/cpu/isr.asm` | **yeni** | 32 giriş kodu + tek ortak kod (register'ları kaydet, C'yi çağır, geri yükle) |
| `arch/x86_64/cpu/exception.c` | **yeni** | Hata ekranı, int3 sayacı, `arch_crash_test` |
| `arch/x86_64/cpu/unwind.c` | **yeni** | Çerçevesiz (yaprak) fonksiyonda hata olursa çağıranı yığının tepesinden bulur |
| `kernel/core/ksym.c`, `kernel/include/ksym.h` | **yeni** | Adres → `fonksiyon+ofset`, çağrı yığını |
| `tools/gen_ksyms.sh` | **yeni** | `nm` çıktısından sembol tablosu (C dizisi) üretir |
| `Makefile` | değişti | İki geçişli bağlama; `make run CRASH=...` |
| `arch/x86_64/config.mk` | değişti | `-fno-omit-frame-pointer -mno-omit-leaf-frame-pointer -fno-shrink-wrap` |
| `arch/x86_64/x86_64.h` | değişti | `struct interrupt_frame`, seçici sabitleri |
| `arch/x86_64/cpu/cpu.c` | değişti | `arch_interrupts_init` artık `gdt_init` + `idt_init` çağırıyor |
| `kernel/include/arch.h` | değişti | `arch_breakpoint`, `arch_breakpoint_count`, `arch_crash_test` |
| `kernel/core/main.c` | değişti | Kesmeler selftest'ten önce kuruluyor; `CRASH_TEST` |
| `kernel/core/panic.c` | değişti | panic artık çağrı yığınını da yazıyor |
| `kernel/core/selftest.c` | değişti | int3 ve sembol tablosu testleri (92 → 97) |

---

## 2. Neden kendi GDT ve IDT'miz?

`ExitBootServices`'ten sonra işlemci hâlâ **bellenimin** (OVMF) tablolarını kullanıyor:

- Bu tablolar "Boot reclaimable" bellekte. O bölgeyi ileride kendi işimize kullanmak istiyoruz.
- Bellenimin istisna işleyicileri artık güvenilir değil: bellenim servisleri kapandı.
- IDT girdileri bir kod seçicisi ister. Bellenimin GDT'sinde hangi numaranın ne olduğunu bilmiyoruz.

Bu sorun **UEFI'ye özgü**. BIOS ile açılan bir sistemde GDT'yi zaten yükleyici kendisi kurar.

### GDT

```
seçici  girdi                 anlamı
0x00    boş                   zorunlu; "seçici yok" demek
0x08    çekirdek kodu (64 bit) L=1: 64 bit kod, DPL=0: çekirdek
0x10    çekirdek verisi       DS, ES, SS
0x18    TSS (16 bayt)         64 bit modda taban adresi 2 girdiye yayılır
```

Yeni GDT'yi yükledikten sonra CS'yi değiştirmek gerekiyor, ama CS'ye `mov` ile yazılamaz.
Bunun yolu **uzak dönüş**: yığına yeni CS'yi ve dönülecek adresi itip `lretq`
çalıştırmak. İşlemci "çağırana dönüyorum" sanır ve CS'yi yığından yükler.

### TSS ve IST

64 bit modda TSS'in tek işi yığın adreslerini tutmak. Biz **IST1**'i çift hata (#DF)
için ayırdık. #DF çoğunlukla yığın bozulduğunda olur. İşleyici aynı bozuk yığını
kullanırsa işlemci üçüncü kez hata verir ve kendini sıfırlar (**triple fault**):
ekranda hiçbir şey göremeyiz. Ayrı yığın sayesinde #DF'de bile hata ekranı çiziliyor.

---

## 3. Bir istisna geldiğinde adım adım ne oluyor?

Örnek: `ud2` komutu (geçersiz komut, vektör 6).

```
1. İŞLEMCİ   IDT[6]'ya bakar → isr_6'nın adresi, seçici 0x08
             yığına SS, RSP, RFLAGS, CS, RIP iter (bu istisnada hata kodu yok)
2. isr_6     sahte hata kodu 0 ve vektör no 6 iter, isr_common'a atlar
3. isr_common 15 genel register'ı iter → yığında artık struct interrupt_frame var
             RDI = RSP (C'ye 1. argüman), call exception_dispatch
4. C         vektör 3 (int3) ise sayacı artırıp döner
             değilse hata ekranını çizer ve sistemi durdurur
5. (int3)    isr_common register'ları geri alır, iretq ile int3'ün ARKASINA döner
```

**Hata kodu tuzağı:** Bazı istisnalarda (8, 10-14, 17, 21, 29, 30) işlemci yığına bir
hata kodu da iter, diğerlerinde itmez. Giriş kodları itmeyenler için sahte bir 0 iter;
böylece C tarafı her seferinde aynı yapıyı görür. Bu yapılmazsa `iretq` yanlış adrese döner.

**Hizalama:** İşlemci yığını 16 bayta hizalayıp başlar. 5 + 1 + 1 = 7 sekizli (56 bayt)
sonra 15 register (120 bayt) daha itilir. Toplam 176 bayt, 16'nın katı: `call`'dan önce
ABI'nin istediği hizalama sağlanmış olur.

---

## 4. Fonksiyon adları nereden geliyor? (İki geçişli bağlama)

Çekirdekte dosya sistemi yok, yani `kernel.elf`'in sembol bölümünü çalışırken okuyamayız.
Çözüm, sembolleri **derleme sırasında çekirdeğin içine gömmek**:

```
 1. geçiş:  *.o + boş tablo   ──ld──►  kernel.pass1.elf
            nm -n kernel.pass1.elf | tools/gen_ksyms.sh  ──►  ksyms.c
                { 0x100000, "arch_early_init" }, { 0x100010, "arch_halt" }, ...
 2. geçiş:  *.o + ksyms.o     ──ld──►  kernel.elf
```

Tablo `.rodata`'ya girer. `.text` ondan önce geldiği için iki geçişte fonksiyon
adresleri değişmez. Makefile bunu yine de denetliyor: adresler değişirse derleme durur.

Arama **ikili arama** ile yapılıyor: "adresi, verilen adrese eşit ya da ondan küçük olan
en büyük fonksiyon". 116 fonksiyonda en fazla 7 adım sürer.

## 5. Çağrı yığını nasıl çıkarılıyor?

`-fno-omit-frame-pointer` ile her fonksiyon girişte şunu yapar:

```
push rbp         ; çağıranın çerçevesini sakla
mov  rbp, rsp    ; RBP = benim çerçevem
```

Böylece yığında bir zincir oluşur: `[RBP]` bir önceki çerçeveyi, `[RBP + 8]` dönüş adresini
gösterir. Hata anındaki RBP'den başlayıp zinciri izleyince çağıranları sırayla buluruz.
`entry.asm` `kernel_main`'i çağırmadan önce RBP'yi 0 yapıyor; zincir orada bitiyor.

### İlk denemede çıkan sorun: çağıran fonksiyon görünmüyordu

`make run CRASH=pf` ilk denendiğinde çağrı yığını şöyleydi:

```
  #0  0x0000000000100570  arch_crash_test+0x80   <- hata burada
  #1  0x00000000001052da  _start+0x3a
```

`kernel_main` eksikti. `arch_crash_test`'i disassemble edince sebep görüldü: gcc, `-O2`'de
**shrink-wrapping** denen bir optimizasyonla `push rbp; mov rbp, rsp` komutlarını yalnızca
yığın kullanan `de` dalına taşımıştı. `pf` dalında çerçeve hiç kurulmuyordu; RBP hâlâ
`kernel_main`'in çerçevesini gösterdiği için zincir bir adım atlıyordu. İki düzeltme yaptık:

1. `-fno-shrink-wrap`: çerçeve her zaman fonksiyonun girişinde kurulsun.
2. `arch/x86_64/cpu/unwind.c`: gcc, yığın kullanmayan kısa **yaprak** fonksiyonlarda
   (`strlen`, `memcpy`...) bu bayraklarla bile çerçeve kurmuyor (81 fonksiyonun yaklaşık 50'si).
   Hata böyle bir fonksiyonda olursa çağıranı bulmak için fonksiyonun ilk baytlarına bakıyoruz:
   `55 48 89 E5` (`push rbp; mov rbp, rsp`) yoksa ya da henüz çalışmadıysa, dönüş adresi yığının
   tepesindedir. Oradaki değeri, **önünde bir `call` komutu varsa** dönüş adresi kabul ediyoruz.

Bu da Aşama 2'deki ABI hatası gibi tahminle değil, disassembly'e bakarak bulundu.

Bozuk bir yığında rastgele bir adresi okumak yeni bir istisnaya yol açar. Bu yüzden
yalnızca çekirdek imajının içindeki, 8 bayt hizalı ve bir öncekinden **yüksek** adreslere
bakıyoruz (yığın aşağı büyür, çağıranın çerçevesi hep yukarıdadır). Bu son koşul döngüye
girmeyi de engelliyor. En fazla 16 çerçeve yazılıyor.

---

## 6. Nasıl test edilir?

```sh
make test               # selftest: 97/97, BAŞARILI
make run                # açılışta "Kesmeler: kendi GDT, TSS ve IDT'miz kuruldu" satırı
```

**Otomatik test:** selftest iki kez `int3` çalıştırıyor. İşleyici sayacı artırıp geri
dönüyor; test sayacın arttığına ve kodun kaldığı yerden devam ettiğine bakıyor. Ayrıca
`selftest_run`'ın adresinin gerçekten "selftest_run" adına çözüldüğünü sınıyor.

**İstisna ekranını görmek** için çekirdeği bilerek hata yapacak şekilde derleyin:

| Komut | İstisna | Beklenen |
|---|---|---|
| `make run CRASH=de` | #DE sıfıra bölme | Hata ekranı, RIP `arch_crash_test+...` |
| `make run CRASH=ud` | #UD geçersiz komut (`ud2`) | Hata ekranı |
| `make run CRASH=gp` | #GP kanonik olmayan adrese yazma | Hata ekranı, hata kodu 0 |
| `make run CRASH=pf` | #PF eşlenmemiş adrese yazma | Hata ekranı, CR2 = `0x00007fff00000000`, "(sayfa yok, yazma, çekirdek)" |
| `make run CRASH=bp` | #BP `int3` | "int3 yakalandı ... devam ediliyor", sonra klavye testi |
| `make run` | (yok) | Normal açılış; `CRASH` bırakılınca main.c kendiliğinden yeniden derlenir |

Hata ekranında beklenen çağrı yığını şuna benzer (adresler değişebilir):

```
Çağrı yığını (en son çağrılan en üstte):
  #0  0x0000000000100586  arch_crash_test+0x86   <- hata burada
  #1  0x0000000000104a1b  kernel_main+0x2cb
  #2  0x00000000001052da  _start+0x3a
```

> **Not:** `pf` testi, bellenimin bu adresi eşlemediğini varsayıyor (OVMF yalnızca fiziksel
> adres genişliği kadar eşler). Ekran yerine normal açılış görürseniz adres eşlenmiş demektir;
> bunu bize yazın. `gp` her durumda çalışır.

### Bir şey ters giderse

| Belirti | Olası sebep |
|---|---|
| QEMU açılıp hemen yeniden başlıyor (döngü) | Triple fault: GDT ya da IDT yanlış. `run.sh`'ta QEMU'ya `-d int,cpu_reset -no-reboot` ekleyip seri logla birlikte gönderin. |
| "istisna sirasinda yeni istisna" | Hata ekranı çizilirken ikinci bir hata oldu. Seri logu gönderin. |
| Derleme "fonksiyon adresleri iki geçiş arasında değişti" diyor | Linker script'te `.rodata` `.text`'ten önceye alınmış olabilir. |
| Çağrı yığınında bir fonksiyon eksik | Yığın bozulmuş ya da çağrı `call` dışında bir yolla (ör. `jmp` ile kuyruk çağrısı) yapılmış olabilir. Ekranı ve `objdump -d` çıktısını gönderin. |

---

## 7. Hocaya anlatırken

- **"Kendi GDT'nizi neden kurdunuz, bellenimin tablosu çalışıyordu?"** Bellenimin tablosu
  geri kazanılacak bellekte duruyor ve istisna işleyicileri artık güvenilir değil. Ayrıca
  IDT girdilerine yazacağımız kod seçicisini bilmemiz gerekiyor.
- **"Sıfıra bölünce ne oluyor?"** İşlemci IDT'nin 0. girdisine bakar, yığına RIP'i ve
  diğer register'ları itip `isr_0`'a atlar. Giriş kodu yığını standart biçime getirip
  C'deki `exception_dispatch`'i çağırır. O da hata ekranını çizer ve sistemi durdurur.
- **"Adres yerine fonksiyon adını nasıl yazıyorsunuz?"** Derlemede `nm` ile sembol listesi
  çıkarıp çekirdeğe gömüyoruz (iki geçişli bağlama). Çağrı zincirini de RBP ile kurulan
  çerçeve zincirini izleyerek buluyoruz.
- **"int3 neden sistemi durdurmuyor?"** int3 bir **tuzak** (trap): işlemci kaydettiği RIP'i
  komutun **arkasına** ayarlar. İşleyici dönünce program kaldığı yerden devam eder.
  Hata ayıklayıcılar (GDB) kesme noktalarını tam olarak böyle koyar.

## 8. Sıradaki adımlar (E4-E7)

PIC'i yeniden ayarlayıp donanım kesmelerini 32-47'ye taşımak, IDT'ye bu vektörleri
eklemek, PIT zamanlayıcısı, yanıp sönen imleç ve klavyeyi IRQ1'e bağlayıp `sti` ile
kesmeleri açmak. `isr.asm`'deki ortak giriş yolu donanım kesmeleri için de kullanılacak.
