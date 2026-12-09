#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""
Pack gta4lwifi images without external tools.

  boot.img : Android boot image header v2 (same layout as the stock SM-T500
             boot.img: page 4096, base 0, kernel @0x8000, ramdisk @0x2000000,
             tags @0x1e00000, dtb @0x1f00000) + "SEANDROIDENFORCE" tail
  dtbo.img : Android DT table (magic 0xd7b7ab1e) with one overlay entry

usage:
  pack.py boot --kernel Image.gz --dtb x.dtb --init init --cmdline "..." -o boot.img
  pack.py dtbo --overlay x.dtbo -o dtbo.img
"""
import argparse
import gzip
import hashlib
import io
import os
import struct
import sys

PAGE = 4096
BASE = 0x00000000
KERNEL_OFF = 0x00008000
RAMDISK_OFF = 0x02000000
SECOND_OFF = 0x00000000
TAGS_OFF = 0x01E00000
DTB_OFF = 0x01F00000
# stock header values (SM-T500, Android 16 port boot.img)
STOCK_OS_VERSION = 0x16000186
STOCK_NAME = b"SRPTD23A008"


def pad(data, page=PAGE):
    return data + b"\0" * ((page - len(data) % page) % page)


def cpio_newc(entries):
    """entries: list of (name, mode, data_or_None). Returns gzip'ed newc cpio."""
    out = io.BytesIO()
    ino = 300000

    def put(name, mode, data):
        nonlocal ino
        ino += 1
        nb = name.encode() + b"\0"
        data = data or b""
        hdr = "070701" + "".join("%08X" % v for v in (
            ino, mode, 0, 0, 1, 0, len(data), 0, 0, 0, 0, len(nb), 0))
        out.write(hdr.encode())
        out.write(nb)
        out.write(b"\0" * ((4 - (110 + len(nb)) % 4) % 4))
        out.write(data)
        out.write(b"\0" * ((4 - len(data) % 4) % 4))

    for name, mode, data in entries:
        put(name, mode, data)
    put("TRAILER!!!", 0, None)
    raw = out.getvalue()
    raw += b"\0" * ((512 - len(raw) % 512) % 512)
    return gzip.compress(raw, 9, mtime=0)


def read_cpio(path):
    """Read a (gzip'ed) newc cpio. Returns [(name, mode, data)]."""
    raw = open(path, "rb").read()
    if raw[:2] == b"\x1f\x8b":
        raw = gzip.decompress(raw)
    out, off = [], 0
    while off + 110 <= len(raw):
        hdr = raw[off:off + 110]
        if hdr[:6] not in (b"070701", b"070702"):
            sys.exit("bad cpio header at %d" % off)
        f = [int(hdr[6 + 8 * i:14 + 8 * i], 16) for i in range(13)]
        mode, fsize, nsize = f[1], f[6], f[11]
        name = raw[off + 110:off + 110 + nsize - 1].decode()
        off += 110 + nsize
        off += (4 - off % 4) % 4
        data = raw[off:off + fsize]
        off += fsize
        off += (4 - off % 4) % 4
        if name == "TRAILER!!!":
            break
        if name not in (".", ""):
            out.append((name, mode, data))
    return out


def bootconfig_blob(text):
    """Android bootconfig trailer appended after the ramdisk."""
    data = text.encode()
    if not data.endswith(b"\n"):
        data += b"\n"
    data += b"\0"
    data += b"\0" * ((4 - len(data) % 4) % 4)
    csum = sum(data) & 0xFFFFFFFF
    return data + struct.pack("<II", len(data), csum) + b"#BOOTCONFIG\n"


def build_ramdisk(init_path, extras=(), merge=None):
    init = open(init_path, "rb").read()
    entries = [
        ("dev", 0o040755, None),
        ("proc", 0o040755, None),
        ("sys", 0o040755, None),
        ("cache", 0o040755, None),
        ("bin", 0o040755, None),
        ("init", 0o100750, init),
    ]
    for spec in extras:  # "path/in/ramdisk=host_file"
        name, host = spec.split("=", 1)
        entries.append((name, 0o100755, open(host, "rb").read()))
    if merge:
        # Android ramdisk: its /init becomes /init.android (chain-loaded)
        have = {e[0] for e in entries}
        for name, mode, data in read_cpio(merge):
            if name == "init":
                name = "init.android"
            if name in have:
                continue
            entries.append((name, mode, data))
            have.add(name)
    return cpio_newc(entries)


def cmd_boot(a):
    kernel = open(a.kernel, "rb").read()
    dtb = open(a.dtb, "rb").read()
    ramdisk = open(a.ramdisk, "rb").read() if a.ramdisk else build_ramdisk(a.init, a.extra or (), a.merge_ramdisk)
    if a.bootconfig:
        ramdisk += bootconfig_blob(open(a.bootconfig).read())
    cmdline = a.cmdline.encode()
    if len(cmdline) > 511:
        sys.exit("cmdline too long (max 511 bytes in header v2)")

    sha = hashlib.sha1()
    for blob in (kernel, ramdisk, b""):  # kernel, ramdisk, second
        sha.update(blob)
        sha.update(struct.pack("<I", len(blob)))
    sha.update(struct.pack("<I", 0))  # recovery dtbo size (empty blob)
    sha.update(dtb)
    sha.update(struct.pack("<I", len(dtb)))
    boot_id = sha.digest().ljust(32, b"\0")

    hdr = b"ANDROID!"
    hdr += struct.pack("<9I", len(kernel), BASE + KERNEL_OFF, len(ramdisk),
                       BASE + RAMDISK_OFF, 0, BASE + SECOND_OFF, BASE + TAGS_OFF,
                       PAGE, 2)
    hdr += struct.pack("<I", a.os_version)
    hdr += STOCK_NAME.ljust(16, b"\0")
    hdr += cmdline.ljust(512, b"\0")
    hdr += boot_id
    hdr += b"".ljust(1024, b"\0")  # extra cmdline
    hdr += struct.pack("<IQI", 0, 0, 1660)  # recovery dtbo size/offset, header size
    hdr += struct.pack("<IQ", len(dtb), BASE + DTB_OFF)
    assert len(hdr) == 1660, len(hdr)

    img = pad(hdr) + pad(kernel) + pad(ramdisk) + pad(dtb)
    img += b"SEANDROIDENFORCE"
    open(a.output, "wb").write(img)
    print("%s: %d bytes (kernel %d, ramdisk %d, dtb %d)" % (
        a.output, len(img), len(kernel), len(ramdisk), len(dtb)))


def cmd_dtbo(a):
    blobs = [open(p, "rb").read() for p in a.overlay]
    hdr_size, ent_size = 32, 32
    off = hdr_size + ent_size * len(blobs)
    entries = b""
    data = b""
    for b in blobs:
        entries += struct.pack(">8I", len(b), off + len(data), 0, 0, 0, 0, 0, 0)
        data += b
    total = off + len(data)
    hdr = struct.pack(">8I", 0xD7B7AB1E, total, hdr_size, ent_size, len(blobs),
                      hdr_size, PAGE, 0)
    open(a.output, "wb").write(hdr + entries + data)
    print("%s: %d bytes, %d overlay(s)" % (a.output, total, len(blobs)))


def main():
    p = argparse.ArgumentParser()
    sub = p.add_subparsers(dest="cmd", required=True)
    b = sub.add_parser("boot")
    b.add_argument("--kernel", required=True)
    b.add_argument("--dtb", required=True)
    g = b.add_mutually_exclusive_group(required=True)
    g.add_argument("--init", help="static /init for a generated ramdisk")
    g.add_argument("--ramdisk", help="prebuilt gzip'ed cpio ramdisk")
    b.add_argument("--extra", action="append", help="name=file added to the generated ramdisk")
    b.add_argument("--merge-ramdisk", help="Android ramdisk (cpio[.gz]) to chain-load; its init -> /init.android")
    b.add_argument("--bootconfig", help="text file appended as Android bootconfig (needs 'bootconfig' in cmdline)")
    b.add_argument("--cmdline", default="")
    b.add_argument("--os-version", type=lambda x: int(x, 0), default=STOCK_OS_VERSION)
    b.add_argument("-o", "--output", required=True)
    d = sub.add_parser("dtbo")
    d.add_argument("--overlay", action="append", required=True)
    d.add_argument("-o", "--output", required=True)
    a = p.parse_args()
    {"boot": cmd_boot, "dtbo": cmd_dtbo}[a.cmd](a)


if __name__ == "__main__":
    main()
