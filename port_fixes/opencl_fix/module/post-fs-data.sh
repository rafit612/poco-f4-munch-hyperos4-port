#!/system/bin/sh
# Bind the official HyperOS 1 (V@0502) OpenCL stack over the porter's Adreno 805 one.
# No metamodule on this KernelSU build, so the module mounts its own files.
MODDIR=${0%/*}
LOG=$MODDIR/mount.log
: > $LOG
for d in lib64 lib; do
  for f in libOpenCL.so libCB.so libllvm-qcom.so; do
    src=$MODDIR/system/vendor/$d/$f; dst=/vendor/$d/$f
    [ -f "$src" ] && [ -f "$dst" ] || { echo "skip $dst" >> $LOG; continue; }
    if mount -o bind "$src" "$dst"; then echo "ok $dst" >> $LOG; else echo "FAIL $dst" >> $LOG; fi
  done
done
