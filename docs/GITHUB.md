# GitHub'a geçiş ve günlük çalışma

Kodu RAR/ZIP ile göndermek yerine tek bir GitHub deposu kullanıyoruz (ara rapordaki R6 riski).
Herkes aynı kopyadan çalışır, kim neyi ne zaman değiştirdi görünür.

---

## 1. Depoyu bir kez kurmak (Efe yapar)

### 1.1 GitHub'da boş depo aç

1. github.com → sağ üstte **+** → **New repository**
2. Repository name: `uefi-os`
3. **Private** seç (bitirme projesi; ders bitene kadar kapalı kalsın)
4. "Add a README", ".gitignore", "license" kutularını **işaretleme** (depoda zaten var)
5. **Create repository**

### 1.2 Ekip arkadaşlarını ekle

Depo → **Settings** → **Collaborators** → **Add people**: Eylem, Celal, Abdullah.
(İstenirse hoca da "Read" yetkisiyle eklenebilir.)

### 1.3 Kodu ilk kez yükle (WSL terminalinde)

```sh
cd ~/uefi-os

# Git'e kim olduğunu söyle (bir kez; GitHub'daki e-postanla aynı olsun)
git config --global user.name  "Efe Furkan YILMAZ"
git config --global user.email "github-e-postan@ornek.com"
git config --global init.defaultBranch main

git init
git add .
git status                       # build/ listede OLMAMALI (.gitignore)
git commit -m "Aşama 4 + klavye adım 1, klasör düzeni ve VS Code ayarları"

git remote add origin https://github.com/KULLANICI_ADIN/uefi-os.git
git push -u origin main
```

`push` şifre isterse GitHub şifresi çalışmaz. İki yoldan biri:

- **Kolay yol:** `sudo apt install gh` ve sonra `gh auth login` (tarayıcıdan onay). Bundan sonra `git push` kendiliğinden çalışır.
- **Token:** GitHub → Settings → Developer settings → Personal access tokens → "Generate new token (classic)", `repo` yetkisi. Şifre sorulunca bu token yapıştırılır.

### 1.4 `main` dalını koru (önerilir)

Depo → **Settings** → **Branches** → **Add branch ruleset** (ya da "Add rule"):
- Branch: `main`
- **Require a pull request before merging** işaretli

Böylece kimse yanlışlıkla `main`'e doğrudan yazamaz.

> Not: Private depolarda bu kural GitHub Pro ister. Öğrenciler için **GitHub Student Developer Pack** ile
> Pro ücretsizdir (education.github.com). Pro yoksa kural zorlanmaz; o zaman bölüm 3'teki akışa elle uyun.

---

## 2. Eylem'in (ve diğerlerinin) ilk kurulumu

```sh
cd ~
git clone https://github.com/KULLANICI_ADI/uefi-os.git
cd uefi-os
make && make test
code .                            # VS Code (WSL eklentisi)
```

Eski `~/uefi-os` klasörü varsa önce adını değiştirin (`mv ~/uefi-os ~/uefi-os-eski`).

---

## 3. Günlük akış (her görev için)

```sh
git switch main
git pull                          # en güncel hâli al

git switch -c eylem/turkce-q      # görev için yeni dal (efe/idt, efe/pit ...)

# ... kodu yaz ...
make test                         # geçmeli

git add -A
git commit -m "Türkçe Q: normal ve Shift tabloları"
git push -u origin eylem/turkce-q
```

Sonra GitHub sayfasında çıkan **Compare & pull request** düğmesine basın:
- Başlık: ne yapıldığı ("Türkçe Q klavye tabloları")
- Açıklama: ne değişti, nasıl test edildi
- Reviewer: diğer kişi

Diğer kişi PR'ı okur, gerekirse yorum yazar, sonra **Merge** eder.
Merge'den sonra herkes `git switch main && git pull` yapar.

### Commit mesajı alışkanlığı

- Kısa ve Türkçe: "IDT: 32 istisna için giriş kodları"
- Bir commit = bir mantıklı değişiklik. "Her şey" adlı dev commit'ler yerine küçük adımlar.

### Çakışma (conflict) olursa

İkiniz aynı satırı değiştirdiyseniz `git pull` çakışma der. VS Code çakışan yerleri
renkli gösterir ("Accept Current / Incoming / Both"). Seçip kaydedin, sonra:

```sh
git add -A
git commit
```

Planda iki kişinin dosyaları ayrı tutulduğu için (`PLAN_ASAMA5.md`, bölüm 2) bu nadir olmalı.

---

## 4. VS Code'da Git

Sol menüde **Source Control** (dal simgesi): değişen dosyalar, farklar, commit ve push
buradan da yapılabilir. Sol alttaki dal adına tıklayarak dal değiştirilir.
`.vscode/settings.json` gezgindeki klasörleri ağaç biçiminde gösterir ve `build/`'i gizler.
