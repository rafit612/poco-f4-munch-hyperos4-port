#!/usr/bin/env python3
"""ota_partition_extract.py <ota.zip URL or path> --list
   ota_partition_extract.py <ota.zip URL or path> <partition> <out.img>

Rebuild one partition image from an Android full-OTA zip (payload.bin) without downloading the whole zip:
over HTTP only the zip directory, the payload manifest and that partition's data are fetched (Range requests).
Resumable (re-run the same command). Every operation is checked against its SHA-256 from the manifest and the
finished image against the partition hash, so the result is byte-exact with the official ROM.
Full OTAs only (REPLACE / REPLACE_BZ / REPLACE_XZ / ZERO / DISCARD), which is what Xiaomi recovery ROMs are.
"""
import bz2, concurrent.futures as cf, hashlib, io, lzma, os, struct, sys, urllib.request, zipfile

SRC = sys.argv[1]
REMOTE = SRC.startswith(("http://", "https://"))


def get(start, length):
    if not REMOTE:
        with open(SRC, "rb") as f:
            f.seek(start); return f.read(length)
    err = None
    for _ in range(8):
        try:
            req = urllib.request.Request(SRC, headers={"Range": f"bytes={start}-{start + length - 1}",
                                                       "User-Agent": "ota-partition-extract"})
            with urllib.request.urlopen(req, timeout=120) as r:
                d = r.read()
            if len(d) == length:
                return d
        except Exception as e:  # retry transient network errors
            err = e
    raise RuntimeError(f"range {start}+{length} failed: {err}")


class RangeFile(io.RawIOBase):
    def __init__(self):
        if REMOTE:
            req = urllib.request.Request(SRC, method="HEAD", headers={"User-Agent": "ota-partition-extract"})
            self.size = int(urllib.request.urlopen(req, timeout=60).headers["Content-Length"])
        else:
            self.size = os.path.getsize(SRC)
        self.pos = 0
    def seekable(self): return True
    def readable(self): return True
    def tell(self): return self.pos
    def seek(self, off, whence=0):
        self.pos = off if whence == 0 else self.pos + off if whence == 1 else self.size + off
        return self.pos
    def read(self, n=-1):
        n = self.size - self.pos if n < 0 else min(n, self.size - self.pos)
        if n <= 0: return b""
        d = get(self.pos, n); self.pos += n; return d


def varint(b, i):
    r = s = 0
    while True:
        c = b[i]; i += 1; r |= (c & 0x7f) << s; s += 7
        if c < 0x80: return r, i


def fields(b):  # minimal protobuf reader (update_metadata.proto)
    i, out = 0, []
    while i < len(b):
        k, i = varint(b, i); f, t = k >> 3, k & 7
        if t == 0: v, i = varint(b, i)
        elif t == 2: l, i = varint(b, i); v = b[i:i + l]; i += l
        elif t == 1: v = b[i:i + 8]; i += 8
        elif t == 5: v = b[i:i + 4]; i += 4
        else: raise ValueError(f"wire type {t}")
        out.append((f, v))
    return out


zi = zipfile.ZipFile(RangeFile()).getinfo("payload.bin")
assert zi.compress_type == zipfile.ZIP_STORED, "payload.bin must be stored"
lh = get(zi.header_offset, 30)
base = zi.header_offset + 30 + struct.unpack("<H", lh[26:28])[0] + struct.unpack("<H", lh[28:30])[0]
hdr = get(base, 24)
assert hdr[:4] == b"CrAU", "not an A/B OTA payload"
_, msize = struct.unpack(">QQ", hdr[4:20]); sigsize = struct.unpack(">I", hdr[20:24])[0]
manifest = get(base + 24, msize)
data_base = base + 24 + msize + sigsize

block, parts = 4096, {}
for f, v in fields(manifest):
    if f == 3: block = v
    elif f == 13:  # PartitionUpdate
        name, ops, size, phash = None, [], 0, None
        for pf, pv in fields(v):
            if pf == 1: name = pv.decode()
            elif pf == 8: ops.append(pv)
            elif pf == 7:
                info = dict(fields(pv)); size, phash = info.get(1, 0), info.get(2)
        parts[name] = (ops, size, phash)

if sys.argv[2] == "--list":
    for n, (ops, size, _) in parts.items():
        print(f"{n:16s} {size / 1048576:9.1f} MB  ops={len(ops)}")
    sys.exit(0)

name, out = sys.argv[2], sys.argv[3]
ops, size, phash = parts[name]
print(f"{name}: {size / 1048576:.1f} MB, {len(ops)} ops", flush=True)


def decode(raw):
    t = off = ln = 0; exts = []; sha = None
    for f, v in fields(raw):
        if f == 1: t = v
        elif f == 2: off = v
        elif f == 3: ln = v
        elif f == 6: e = dict(fields(v)); exts.append((e.get(1, 0), e.get(2, 0)))
        elif f == 8: sha = v
    return t, off, ln, exts, sha


def run(raw):
    t, off, ln, exts, sha = decode(raw)
    if t in (6, 7):  # ZERO, DISCARD
        return exts, None
    d = get(data_base + off, ln)
    if sha and hashlib.sha256(d).digest() != sha:
        raise RuntimeError("operation data SHA-256 mismatch")
    if t == 1: d = bz2.decompress(d)
    elif t == 8: d = lzma.decompress(d)
    elif t != 0: raise RuntimeError(f"operation type {t} not supported (delta OTA?)")
    return exts, d


resume = os.path.exists(out) and os.path.getsize(out) == size
start = 0
if resume:  # restart a little before the first operation whose last block is still empty
    with open(out, "rb") as fi:
        for idx, raw in enumerate(ops):
            t, _, _, exts, _ = decode(raw)
            if t in (6, 7) or not exts: continue
            s0, n0 = exts[-1]; fi.seek((s0 + n0 - 1) * block)
            if fi.read(block) == b"\0" * block:
                start = max(0, idx - 16); break
        else:
            start = len(ops)
    print(f"resuming at operation {start}/{len(ops)}", flush=True)

with open(out, "r+b" if resume else "wb") as fo:
    if not resume: fo.truncate(size)
    done = start
    with cf.ThreadPoolExecutor(16) as ex:
        for exts, d in ex.map(run, ops[start:]):
            pos = 0
            for s, n in exts:
                fo.seek(s * block)
                if d is None: fo.write(b"\0" * n * block)
                else: fo.write(d[pos:pos + n * block]); pos += n * block
            done += 1
            if done % 50 == 0: print(f"{done}/{len(ops)}", flush=True)

h = hashlib.sha256()
with open(out, "rb") as f:
    for chunk in iter(lambda: f.read(1 << 22), b""): h.update(chunk)
ok = phash is None or h.digest() == phash
print(f"{out}: sha256 {h.hexdigest()} -> {'MATCHES the manifest' if ok else 'MISMATCH (delete it and re-run)'}")
sys.exit(0 if ok else 1)
