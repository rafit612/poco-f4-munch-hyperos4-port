# OpenCL compiler fix (CapCut export crash), 2026-11-28

## Problem
Every CapCut (com.lemon.lvoverseas 20.3.0) export crashed with SIGABRT on thread `VE-InvisibleUnit`:

```
liblens.so -> clBuildProgram -> libCB.so cb_build_program -> libadreno_compiler_cl.so
  QCLCCompilerCore::cl_compiler_link_program -> clang::LeaveContext -> ~LLVMContext -> llvm::LLVMAssert -> abort()
```

7 of 7 CapCut tombstones were this exact stack. The port's vendor has the porter's Adreno **V@0805.0** driver
(LA.VENDOR.12.3.11, built 11/07/24; OpenCL compiler **E031.48.01.00**) on top of the official V816.0.9.0 vendor,
whose own driver is **V@0502.0** (compiler E031.37.12.07). The kernel is not involved (no kgsl faults, no OOM).

## Root cause (reproduced without CapCut, `repro/`)
CapCut's invisible watermark (in `liblens.so`: `rgb2yuv`, `wm_add`, `fast_dct_8x8`, `block_calc_wm`,
`matrix_multiply` ...) runs on every export. Its OpenCL source is plain text in `liblens.so`. Compiling it with the
phone's driver from a standalone test (`repro/clbuild.c`) aborts the same way. Bisected per kernel: only
`fast_dct_8x8` and `matrix_multiply` abort the 805 compiler. Both are valid OpenCL: two private `float[64]` arrays and
triple-nested 8x8 loops multiplying with a `__constant float A[64]` table (an 8x8 DCT). `repro/clrun.c` runs such a
DCT on images and checks it against the CPU: 805 aborts at build; 0502 builds, runs and matches (max error 4.8e-7).
Not a race: the second thread in clBuildProgram was waiting on the driver mutex.

## Fix
Replace only the OpenCL front end and compiler with the official HyperOS 1 OS1.0.9.0.ULMMIXM files (64 and 32 bit):

| file | 805 (port) | 0502 (official) |
|---|---|---|
| `libOpenCL.so` | ICD loader -> `libOpenCL_adreno.so` | full OpenCL 2.0 driver |
| `libCB.so` | 11 MB, loads `libadreno_compiler_cl.so` | 3 MB, compiler in `libllvm-qcom.so` |
| `libllvm-qcom.so` | 229 KB helper | 30 MB OpenCL compiler |

`libgsl`, `libadreno_utils`, GLES and Vulkan stay 805. GLES 805 only `dlopen`s `libCB.so` for
`cb_get_sync_obj_from_cl_event_qcom`, which the 0502 `libCB.so` exports. `libOpenCL_adreno.so` and
`libadreno_compiler_cl.so` become unused (left in place). SELinux labels: `same_process_hal_file` (unchanged).

Checked on the phone after the change: CapCut 1080x1920 HEVC export (60 s, 1798 frames, decodes cleanly), MIUI camera
photos, CapCut and camera both mapping the 0502 libraries, no new tombstones.

## Files
- `fetch_stock_opencl.sh` downloads only the official vendor partition (`tools/ota_partition_extract.py`, HTTP Range,
  every operation and the image checked against the OTA manifest SHA-256), extracts the 6 files into
  `secure_build/payload_opencl/vendor/` (checked against `SHA256SUMS.txt`) and builds `munch_opencl_fix.zip`.
  Xiaomi/Qualcomm binaries are not committed (see `.gitignore`).
- `module/`: KernelSU module source. This KernelSU (ReSukiSU 4.2) has no mount metamodule, so module files are not
  mounted by ksud; `post-fs-data.sh` bind-mounts the 6 files itself and writes `mount.log`.
- `repro/`: `clbuild.c` (compile one .cl with the vendor driver), `clrun.c` (run an 8x8 DCT and compare with the CPU),
  `nsrun.c` (bind files over /vendor in a private mount namespace only; build with the NDK, run as root).

## Image build
```
bash port_fixes/opencl_fix/fetch_stock_opencl.sh
tools/erofs/root/usr/bin/erofsfuse <release vendor.img> $W/port/vendor
W=$W PAYLOAD=$PWD/secure_build/payload_opencl OUT=$PWD/secure_build/out_opencl PARTS=vendor bash secure_build/build_tele.sh
bash secure_build/flash_vendor_nowipe.sh secure_build/out_opencl "OpenCL 0502"
```
Built 2026-11-28 on the T20261031b vendor (dumped from vendor_a): kept 3927, replaced 6, unlabeled 0, errors 0,
0 symlinks crossing a block; vendor.img sha256 `e546d1719bec6d303f4dc286234df1f7c8cfd3e631d1b2f57f0a82843117a9f8`
(1,129,762,816 bytes, ~31 MB larger; fastbootd resizes the logical partition, super had 2.1 GB free).

## Notes for testing on this phone
- toybox `mount --make-rprivate` is accepted but does nothing; bind mounts made after `unshare -m` propagate to the
  whole system. Use `repro/nsrun.c` (unshare + MS_PRIVATE, refuses if /vendor is still shared).
- `adb shell su -c 'a; b'` passes only the first word to su; push a script and run `su -c 'sh script'`.
- Loop mounting an image under /data/local/tmp is denied; `fsck.erofs --extract` on the phone works.
