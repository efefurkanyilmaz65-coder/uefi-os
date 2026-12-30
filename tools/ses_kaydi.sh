#!/usr/bin/env bash
# Bir ses kaydını konuş komutunun kaydı yapar (telefon kaydı, m4a, mp3, wav...).
#   ./tools/ses_kaydi.sh kaydim.m4a
# Gereken: sudo apt install ffmpeg
set -euo pipefail
[ $# -eq 1 ] || { echo "Kullanım: $0 <ses dosyası>"; exit 1; }
[ -f "$1" ] || { echo "Dosya bulunamadı: $1"; exit 1; }
command -v ffmpeg > /dev/null || { echo "ffmpeg yok: sudo apt install ffmpeg"; exit 1; }
out="$(dirname "$0")/../ses/konus.wav"
# Tek kanal, 16 kHz, 16 bit: konuşma için yeterli, çekirdek küçük kalır.
ffmpeg -v error -y -i "$1" -af loudnorm -ar 16000 -ac 1 -c:a pcm_s16le "$out.yeni.wav"
mv "$out.yeni.wav" "$out"
echo "Tamam. Cümlelerin başlama anlarını ses/konus.txt içinde düzeltin, sonra: make run"
