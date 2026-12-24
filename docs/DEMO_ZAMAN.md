# zaman: bilgisayarı geçmişe döndür

| Komut | Ne yapar |
|---|---|
| `zaman kaydet` | Şu anı RAM'e kopyalar (en çok 8 kayıt; QEMU'da 256 MiB ile 7) |
| `zaman geri` | Son kayda döner |
| `zaman` | **Zaman koridoru:** kayıtların gerçek ekranları arka arkaya dizilir, okla gezilir, Enter ile o ana gidilir |

**Nasıl çalışıyor?** Çekirdeğin değişebilen her şeyi (`.data`, `.bss`, yığın) `linker.ld`'de
`__data_start` ile `__kernel_end` arasında. Kayıt, bu ~4,2 MiB'ın 16-64 MiB arasındaki boş
RAM'e kopyası. Dönüşte kopya yerine yazılır.

- **En zor yer:** Kopyalanan bölgenin içinde o an kullandığımız yığın da var. Bu yüzden
  kopyayı yığın kullanmayan tek komut (`rep movsb`) yapıyor: `arch/x86_64/cpu/snapshot.asm`.
- `arch_snapshot_save` **iki kez döner**: kaydedince 0, geri dönülünce aynı yerden 1.
- Kayıt listesi bölgenin dışında durur; yoksa geçmişe dönünce sonraki kayıtlar unutulurdu.
  Bu sayede geçmişe gidip sonra **geleceğe** de dönülebilir.
- Donanım dönmez. Dönüşte çekirdeğin saati geri gider, işlemcinin sayacı (TSC) gitmez;
  ekranda ikisi yan yana yazılır.

**Sürpriz:** Koridor. Resimler kayıt anındaki konsol hücrelerinden üretilir; "o andan beri
kaç bayt değişti" sayısı kopya ile şimdiki bellek karşılaştırılarak bulunur.

**Gösterim sırası:** `zaman kaydet` → `color kırmızı`, `oyun`, birkaç komut → `zaman` → yukarı ok → Enter.

**Test:** `tests/zaman.sh` iki kez geri döner; ekranı piksel piksel, komut geçmişini ve saati denetler.

**Hocaya:** "Çekirdeğin bütün durumunun nerede durduğunu bildiğimiz için onu dondurup geri
yükleyebiliyoruz. Sanal makinenin özelliği değil, bizim 30 satır assembly'miz."
