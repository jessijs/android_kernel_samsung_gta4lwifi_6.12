#!/usr/bin/env python3
"""Build a release boot image (header v2) from a working base image.

- kernel and DTB replaced (like repack_kd.py);
- cmdline: drops the debug parameters (androidboot.selinux=permissive, k612.adb,
  the kernel log on the screen) and adds a quiet console (configs/cmdline-release.txt);
- ramdisk: the phase-1 probe-init wrapper (/init, which waits 5 s before
  chain-loading) is removed and /init.android becomes /init again.

usage: mk_release_boot.py base.img Image.gz dtb out.img
"""
import gzip
import hashlib
import struct
import sys

DROP = {"androidboot.selinux=permissive", "k612.adb", "console=tty0", "loglevel=4",
        "fbcon=rotate:0", "quiet", "loglevel=3", "fbcon=map:9", "vt.global_cursor_default=0"}
ADD = ["quiet", "loglevel=3", "fbcon=map:9", "vt.global_cursor_default=0"]


def pad(n, page):
    return (n + page - 1) // page * page


def cpio_entries(d):
    i = 0
    while True:
        h = d[i:i + 110]
        assert h[:6] == b"070701", h[:6]
        ns = int(h[94:102], 16)
        fs = int(h[54:62], 16)
        name = d[i + 110:i + 110 + ns - 1].decode()
        j = (i + 110 + ns + 3) & ~3
        data = d[j:j + fs]
        i = (j + fs + 3) & ~3
        yield name, h, data
        if name == "TRAILER!!!":
            return


def cpio_entry(h, name, data):
    nb = name.encode() + b"\0"
    h = bytearray(h)
    h[94:102] = b"%08X" % len(nb)
    h[54:62] = b"%08X" % len(data)
    out = bytes(h) + nb
    out += b"\0" * (((len(out) + 3) & ~3) - len(out))
    out += data
    out += b"\0" * (((len(out) + 3) & ~3) - len(out))
    return out


def fix_ramdisk(rd):
    d = gzip.decompress(rd)
    out = b""
    names = [n for n, _, _ in cpio_entries(d)]
    assert "init.android" in names and "init" in names, "no probe-init wrapper"
    for name, h, data in cpio_entries(d):
        if name == "init":
            continue
        if name == "init.android":
            name = "init"
        out += cpio_entry(h, name, data)
    out += b"\0" * (pad(len(out), 512) - len(out))
    return gzip.compress(out, 9, mtime=0)


def main():
    base, kpath, dpath, out = sys.argv[1:5]
    b = open(base, "rb").read()
    assert b[:8] == b"ANDROID!"
    ksz, _, rsz, _, ssz, _, _, page, hver = struct.unpack_from("<9I", b, 8)
    assert hver == 2
    rdo_sz, = struct.unpack_from("<I", b, 1632)
    assert rdo_sz == 0
    _, dtb_sz = struct.unpack_from("<II", b, 1644)
    off = page
    off += pad(ksz, page)
    r_off = off; off += pad(rsz, page)
    s_off = off; off += pad(ssz, page)
    off += pad(dtb_sz, page)
    trailer = b[off:]
    ramdisk = fix_ramdisk(b[r_off:r_off + rsz])
    second = b[s_off:s_off + ssz]
    kernel = open(kpath, "rb").read()
    dtb = open(dpath, "rb").read()

    hdr = bytearray(b[:page])
    cmd = hdr[64:64 + 512].split(b"\0")[0].decode()
    extra = hdr[608:608 + 1024].split(b"\0")[0].decode()
    assert not extra, "extra cmdline not handled"
    new = " ".join([p for p in cmd.split() if p not in DROP] + ADD)
    hdr[64:64 + 512] = new.encode().ljust(512, b"\0")
    struct.pack_into("<I", hdr, 8, len(kernel))
    struct.pack_into("<I", hdr, 16, len(ramdisk))
    struct.pack_into("<I", hdr, 1648, len(dtb))
    sha = hashlib.sha1()
    for blob in (kernel, ramdisk, second):
        sha.update(blob); sha.update(struct.pack("<I", len(blob)))
    sha.update(b""); sha.update(struct.pack("<I", 0))
    sha.update(dtb); sha.update(struct.pack("<I", len(dtb)))
    hdr[576:608] = sha.digest().ljust(32, b"\0")

    with open(out, "wb") as f:
        for blob in (bytes(hdr), kernel, ramdisk, second, dtb):
            f.write(blob)
            f.write(b"\0" * (pad(len(blob), page) - len(blob)))
        f.write(trailer)
    print("cmdline:", new)
    print(f"{out}: kernel {len(kernel)} ramdisk {len(ramdisk)} (was {rsz}) dtb {len(dtb)}")


if __name__ == "__main__":
    main()
