#!/bin/bash
# Fetch the official HyperOS 1 (OS1.0.9.0.ULMMIXM, vendor V816.0.9.0) OpenCL stack into
#   secure_build/payload_opencl/vendor/lib{,64}/   (for build_tele.sh, PARTS=vendor)
# and build the KernelSU module zip  port_fixes/opencl_fix/munch_opencl_fix.zip.
# Only the vendor partition is downloaded (~1.1 GB via HTTP Range), not the 4.7 GB ROM zip.
# Extraction uses fsck.erofs from tools/erofs, the host, or (fallback) the phone over adb.
set -e
B="$(cd "$(dirname "$0")/../.." && pwd)"; F="$B/port_fixes/opencl_fix"; Y="$B/secure_build/payload_opencl"
URL="${URL:-https://bigota.d.miui.com/OS1.0.9.0.ULMMIXM/miui_MUNCHGlobal_OS1.0.9.0.ULMMIXM_7b798621ce_14.0.zip}"
W="${W:-$B/secure_build/work/opencl}"; IMG="$W/vendor_OS1.0.9.0.img"
FILES="lib64/libOpenCL.so lib64/libCB.so lib64/libllvm-qcom.so lib/libOpenCL.so lib/libCB.so lib/libllvm-qcom.so"
mkdir -p "$W"

python3 -I "$B/tools/ota_partition_extract.py" "$URL" vendor "$IMG"

X="$W/extract"; rm -rf "$X"
FSCK=""; for c in "$B/tools/erofs/root/usr/bin/fsck.erofs" "$(command -v fsck.erofs || true)"; do [ -x "$c" ] && { FSCK="$c"; break; }; done
if [ -n "$FSCK" ]; then
    "$FSCK" --extract="$X" "$IMG" > /dev/null
else
    echo "no fsck.erofs on this PC: extracting on the phone (adb + root)"
    ADB="${ADB:-adb}"; R=/data/local/tmp/opencl_fix
    $ADB shell "mkdir -p $R"; $ADB push "$IMG" $R/vendor.img > /dev/null
    printf 'cd %s && rm -rf x && fsck.erofs --extract=x vendor.img >/dev/null\n' "$R" > "$W/x.sh"
    $ADB push "$W/x.sh" $R/x.sh > /dev/null; $ADB shell su -c "sh $R/x.sh"
    for f in $FILES; do mkdir -p "$X/$(dirname $f)"; $ADB exec-out su -c "cat $R/x/$f" > "$X/$f"; done
    printf 'rm -rf %s\n' "$R" > "$W/c.sh"; $ADB push "$W/c.sh" /data/local/tmp/opencl_fix_clean.sh > /dev/null
    $ADB shell su -c "sh /data/local/tmp/opencl_fix_clean.sh; rm -f /data/local/tmp/opencl_fix_clean.sh"
fi

for f in $FILES; do mkdir -p "$Y/vendor/$(dirname $f)"; cp "$X/$f" "$Y/vendor/$f"; done
(cd "$Y" && sha256sum -c "$F/SHA256SUMS.txt")

M="$W/module"; rm -rf "$M"; cp -r "$F/module" "$M"; mkdir -p "$M/system"
cp -r "$Y/vendor" "$M/system/vendor"
mkdir -p "$M/META-INF/com/google/android"; echo '#MAGISK' > "$M/META-INF/com/google/android/updater-script"
printf '#!/sbin/sh\n' > "$M/META-INF/com/google/android/update-binary"
rm -f "$F/munch_opencl_fix.zip"; (cd "$M" && zip -qr "$F/munch_opencl_fix.zip" .)
echo "payload: $Y/vendor  module: $F/munch_opencl_fix.zip"
echo "image:   W=<mount work dir> PAYLOAD=$Y OUT=$B/secure_build/out_opencl PARTS=vendor $B/secure_build/build_tele.sh"
