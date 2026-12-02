#!/bin/sh
# gen_ksyms.sh — "nm -n kernel.elf" çıktısından çekirdeğe gömülecek sembol tablosunu üretir.
# Kullanım: nm -n kernel.elf | tools/gen_ksyms.sh > ksyms.c
# Yalnızca kod (t/T) sembolleri alınır. "__" ile başlayanlar linker işaretleridir
# (__kernel_start vb.), fonksiyon değildir; onlar atlanır.
# Tablonun sonuna adresi en büyük olan bir bekçi (sentinel) girdisi konur: dizi hiç
# boş kalmaz (C boş diziye izin vermez) ve ikili arama son fonksiyonun ötesine taşmaz.
echo '/* Bu dosya tools/gen_ksyms.sh tarafından otomatik üretildi. Elle düzenlemeyin. */'
echo '#include "ksym.h"'
echo 'const struct ksym ksym_table[] = {'
awk '$2 ~ /^[tT]$/ && $3 !~ /^__/ && $3 !~ /^\./ { printf "    { 0x%sULL, \"%s\" },\n", $1, $3; n++ }
     END { printf "    { 0xFFFFFFFFFFFFFFFFULL, \"(son)\" },\n};\nconst uint32_t ksym_count = %d;\n", n }'
