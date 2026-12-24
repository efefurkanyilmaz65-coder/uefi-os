# Özellik testleri

`make test`, bu klasördeki her `*.sh` dosyasını çekirdek açıkken sırayla çalıştırır.
Yeni bir özelliğin testi için `run.sh`'a dokunmayın, buraya kendi dosyanızı ekleyin:

```sh
# tests/saat.sh
send_line "saat"          # komutu yaz, Enter'a bas (harfler ve boşluk)
sleep 1
send_key esc              # tek tuş (QEMU adıyla)
expect_log "Saat kapatıldı"   # seri logda bu yazı çıkmalı; son satır sonucu belirler
```

Dosya, komut satırı boşta (`> `) iken başlar ve öyle bitmelidir.
