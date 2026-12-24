# derle: çekirdeğin içinde bir derleyici

**Ne görüyoruz?** Üste bir formül yazılır, ör. `x^y+t`. Her tuşta formül x86-64 makine koduna
çevrilir, sağda baytları ve Türkçe karşılıkları görünür. Soldaki her nokta, o baytlar
işlemciye çalıştırılarak boyanır. Tab örnekler arasında gezer. `derle x*y/20+t` de olur.

**Nasıl çalışıyor?**
- `kernel/lib/formula.c`: Formülü soldan sağa okur. Her öncelik düzeyi bir sonrakini çağırır
  (özyinelemeli iniş) ve okurken kod ürettirir.
- `arch/x86_64/cpu/jit.c`: Belleğe komut baytlarını yazar, ör. toplama için `01 c8`.
  Sonra sayfanın "çalıştırılamaz" (NX) işaretini kaldırır ve adresi fonksiyon gibi çağırır.
- Hatalı formülde son geçerli kod çalışmaya devam eder: yenisi ayrı bir tampona derlenir.
- Sıfıra bölmede üretilen kod bölmenin üstünden atlar ve 0 verir.
- Resmi bütün çekirdekler birlikte çizer (`smp.h`).

**Doğrulama:** Açılışta 13 formülün sonucu elle hesaplanmış değerlerle karşılaştırılır.
`tests/derle.sh` klavyeden formül yazıp sonucu bash'in hesabıyla karşılaştırır.

**Ölçüm (QEMU, yazılım emülasyonu, 4 çekirdek):** `x^y+t` 57 µs'de 39 bayta derlendi,
saniyede yaklaşık 53 milyon nokta hesapladı.

**Hocaya:** "Tarayıcıların JavaScript'i hızlandırmak için yaptığı işin (JIT derleme) küçüğü.
Program kendi yazdığı baytları çalıştırıyor: kod da bellekteki bir veridir."
