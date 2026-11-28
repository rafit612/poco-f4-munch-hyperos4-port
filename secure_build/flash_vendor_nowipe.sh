#!/bin/bash
# NO-WIPE update of the vendor partition only (user data is never touched: no erase, no -w).
#   bash flash_vendor_nowipe.sh <dir with vendor.img + SHA256SUMS> "<log note>"
# vendor is a logical partition in super: fastbootd resizes it (out_opencl vendor.img is ~31 MB larger; super had
# 2.1 GB free on 2026-11-28). Rollback = run it again with the previous image dir (e.g. a dump of the old vendor_a).
set -u
B="$(cd "$(dirname "$0")/.." && pwd)"
ADB=${ADB:-/home/odoo-dbsl/Android/Sdk/platform-tools/adb}
FB=${FB:-$(command -v fastboot || echo /home/odoo-dbsl/Android/Sdk/platform-tools/fastboot)}
IMG=${1:?image dir}; NOTE=${2:-vendor update}
LOG="$B/secure_build/flash_global.log"
log() { echo "$(date +%T) $*" | tee -a "$LOG"; }

[ -s "$IMG/vendor.img" ] || { log "FAILED: $IMG/vendor.img missing"; exit 1; }
(cd "$IMG" && sha256sum -c SHA256SUMS 2>&1 | grep -E "vendor.img") | grep -q ": OK" || { log "FAILED: vendor.img checksum mismatch, nothing flashed"; exit 1; }
log "NO-WIPE update: vendor ($NOTE) from $IMG"

if "$ADB" get-state >/dev/null 2>&1; then log "adb: rebooting to fastbootd"; "$ADB" reboot fastboot
else log "no adb device: assuming the phone is already in fastboot"; "$FB" reboot fastboot >/dev/null 2>&1; fi
for i in $(seq 1 60); do [ "$("$FB" getvar is-userspace 2>&1 | grep -o 'yes')" = "yes" ] && break; sleep 2; done
[ "$("$FB" getvar is-userspace 2>&1 | grep -o 'yes')" = "yes" ] || { log "FAILED: phone did not reach fastbootd (nothing flashed)"; exit 1; }
log "in fastbootd, slot $("$FB" getvar current-slot 2>&1 | grep -o 'current-slot: .*')"

log "flashing vendor ($(du -h "$IMG/vendor.img" | cut -f1))"
if "$FB" flash vendor "$IMG/vendor.img" 2>&1 | tee -a "$LOG" | grep -qiE "^FAILED|error"; then
    log "FAILED while flashing vendor - run again with the previous image dir"; exit 1
fi
log "rebooting (no wipe)"; "$FB" reboot 2>&1 | tee -a "$LOG"
log "DONE"
