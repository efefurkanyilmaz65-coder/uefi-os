# ACPI'den okunan çekirdek sayısı, QEMU'ya verilenle (run.sh, -smp) aynı olmalı.
send_line "çekirdekler"
expect_log "Bu bilgisayarda $CORES çekirdek var. APIC numaraları: 0 1"
