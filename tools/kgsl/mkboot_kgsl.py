"""Boots de teste do KGSL: troca so o kernel do boot 6.12 da Equinox.
Uso: python3 mkboot_kgsl.py <boot_equinox_612_v1.img> <pasta do artefato do CI> <pasta de saida> <versao>
Sai boot_kgsl_<v>.img (GPU no KGSL) e boot_mesa_btf_<v>.img (mesmo kernel, GPU no Mesa, como hoje)."""
import gzip, hashlib, struct, sys
base, ci, out, ver = sys.argv[1:]
rd = lambda p: open(p, "rb").read()
pad = lambda n, p: (n + p - 1) // p * p
def split(b):
    assert b[:8] == b"ANDROID!"
    ks, _, rs, _, ss, _, _, page, hv, _ = struct.unpack_from("<10I", b, 8); assert hv == 2
    assert struct.unpack_from("<I", b, 1632)[0] == 0; ds, = struct.unpack_from("<I", b, 1648); o = page; r = {"page": page, "h": b[:page]}
    for n, s in (("k", ks), ("r", rs), ("s", ss), ("d", ds)): r[n] = b[o:o + s]; o += pad(s, page)
    r["t"] = b[o:]; return r
B = split(rd(base)); k = rd(ci + "/Image.gz"); page = B["page"]
assert rd(ci + "/gta4lwifi.dtb") == B["d"], "o DTB mudou"
img = gzip.decompress(k); tam = struct.unpack_from("<Q", img, 16)[0]
print(f"Image {len(img)} bytes; em memoria {tam} (atual {struct.unpack_from('<Q', gzip.decompress(B['k']), 16)[0]})")
assert 0x8000 + tam < 0x5700000, "o kernel passa dos 87 MB reservados"  # inicio da area do hyp a partir da base
for nome, extra in (("kgsl", b" msm.skip_gpu=1 msm_kgsl.enable=1"), ("mesa_btf", b"")):
    h = bytearray(B["h"]); struct.pack_into("<I", h, 8, len(k))
    c = (h[64:576] + h[608:1632]).replace(b"\0", b"") + extra; assert len(c) < 512
    h[64:576] = c.ljust(512, b"\0"); h[608:1632] = bytes(1024); s = hashlib.sha1()
    for x in (k, B["r"], B["s"]): s.update(x); s.update(struct.pack("<I", len(x)))
    s.update(struct.pack("<I", 0)); s.update(B["d"]); s.update(struct.pack("<I", len(B["d"]))); h[576:608] = s.digest().ljust(32, b"\0")
    o = b"".join(x + b"\0" * (pad(len(x), page) - len(x)) for x in (bytes(h), k, B["r"], B["s"], B["d"])) + B["t"]
    p = f"{out}/boot_{nome}_{ver}.img"; open(p, "wb").write(o); z = split(rd(p))
    assert z["k"] == k and z["r"] == B["r"] and z["d"] == B["d"] and z["t"] == B["t"]
    print(p, len(o), hashlib.sha256(o).hexdigest()); print("  cmdline:", c.decode())
