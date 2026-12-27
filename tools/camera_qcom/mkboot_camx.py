"""Boot de teste da camera da Qualcomm: o boot_kgsl_v4 com o kernel novo e o DTB -camx. Ramdisk e cmdline nao mudam.
Uso: python3 mkboot_camx.py <boot_kgsl_v4.img> <pasta do artefato do CI> <boot de saida>"""
import gzip, hashlib, os, struct, sys
base, ci, out = sys.argv[1:]
rd = lambda p: open(p, "rb").read()
pad = lambda n, p: (n + p - 1) // p * p
def split(b):
    assert b[:8] == b"ANDROID!"
    ks, _, rs, _, ss, _, _, page, hv, _ = struct.unpack_from("<10I", b, 8); assert hv == 2
    assert struct.unpack_from("<I", b, 1632)[0] == 0; ds, = struct.unpack_from("<I", b, 1648); o = page; r = {"page": page, "h": b[:page]}
    for n, s in (("k", ks), ("r", rs), ("s", ss), ("d", ds)): r[n] = b[o:o + s]; o += pad(s, page)
    r["t"] = b[o:]; return r
def sha1(r):
    s = hashlib.sha1()
    for x in (r["k"], r["r"], r["s"]): s.update(x); s.update(struct.pack("<I", len(x)))
    s.update(struct.pack("<I", 0)); s.update(r["d"]); s.update(struct.pack("<I", len(r["d"]))); return s.digest()
assert not os.path.exists(out), out + " ja existe"
b = rd(base); assert hashlib.sha256(b).hexdigest() == "c197d309ae9a4389ee50ee10db20357b8682e83ba5aecb0ab0d089a04dadc091", "base errada"
B = split(b); page = B["page"]; assert B["h"][576:596] == sha1(B); k = rd(ci + "/Image.gz"); d = rd(ci + "/gta4lwifi-camx.dtb")
assert rd(ci + "/gta4lwifi.dtb") == B["d"], "o DTB normal mudou"
assert d[:4] == b"\xd0\x0d\xfe\xed" and struct.unpack_from(">I", d, 4)[0] == len(d) and b"qcom,camera_shikra\0" in d and b"qcom,camera_shikra\0" not in B["d"]
img = gzip.decompress(k); tam = struct.unpack_from("<Q", img, 16)[0]
print(f"Image {len(img)} bytes; em memoria {tam} (atual {struct.unpack_from('<Q', gzip.decompress(B['k']), 16)[0]}); limite {0x5700000 - 0x8000}")
assert 0x8000 + tam < 0x5700000, "o kernel passa dos 87 MB reservados"
N = dict(B, k=k, d=d); h = bytearray(B["h"]); struct.pack_into("<I", h, 8, len(k)); struct.pack_into("<I", h, 1648, len(d)); h[576:608] = sha1(N).ljust(32, b"\0")
o = b"".join(x + b"\0" * (pad(len(x), page) - len(x)) for x in (bytes(h), k, B["r"], B["s"], d)) + B["t"]
# o cabecalho v2 guarda o endereco do DTB, que nao depende do tamanho
z = split(o); assert z["k"] == k and z["r"] == B["r"] and z["d"] == d and z["t"] == B["t"] and z["h"][64:576] == B["h"][64:576]
print(f"cauda do boot base: {len(B['t'])} bytes; saida {len(o)} (base {len(b)})")
open(out, "wb").write(o); print(out, hashlib.sha256(o).hexdigest()); print("cmdline:", z["h"][64:576].rstrip(b"\0").decode())
