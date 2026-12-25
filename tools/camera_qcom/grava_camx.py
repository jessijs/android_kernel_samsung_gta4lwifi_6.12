"""Teste da camera da Qualcomm no SM-T500: grava vendor e boot numa so ida ao recovery (Advanced > Enable ADB). Nao toca em mais nada e nao reinicia.
Uso: python grava_camx.py              confere tudo e nao grava (sistema ligado ou recovery)
     python grava_camx.py camx         grava vendor camx v1 e boot camx v1 (so com a frase escrita do Joao)
     python grava_camx.py camx2 boot   troca so o boot pelo boot camx v2 (com a frase escrita do Joao)
     python grava_camx.py v4 | v3      volta ao vendor e ao boot KGSL v4 ou v3 (camera de antes)
     python grava_camx.py camx boot    so uma das duas partes (vendor ou boot)
Pode rodar de novo se o USB cair: o que ja esta certo nao e regravado."""
import hashlib, json, os, sys, tempfile
R = r'C:\k612\kgsl612'; O = R + '\\out\\'; C = r'C:\k612\camera_qcom'; CO = C + '\\out\\'
# adb, sh, tenta, sha, le, grava, copia, DEV, CH, Queda: as mesmas funcoes ja usadas no tablet pelo grava_v4.py
s = open(R + r'\scripts\grava_kgsl.py', encoding='utf-8').read(); a = s.index('import hashlib'); b = s.index('modo = sys.argv')
exec('\n'.join(l for l in s[a:b].splitlines() if not l.startswith('IMG =')))
V = C + r'\volta'
H1 = json.load(open(CO + 'hashes.json')); H = {'v3': {'vendor': 'c62cb97a2295e51a537285714c58ce846fd2aa70e6250da5c8214657685b37ad', 'boot': '2741a6cf41cefdb6e4be0ca46fa8e8b121e1827ba5afa61600e4f72d9cb98391'},
     'v4': {'vendor': '8a9882607fdc4d60865f7d927f85a37e7c457fe8bd5d73d9cba39005c97a948a', 'boot': 'c197d309ae9a4389ee50ee10db20357b8682e83ba5aecb0ab0d089a04dadc091'},
     'camx': H1, 'camx2': dict(H1, boot=json.load(open(CO + 'hashes_v2.json'))['boot'])}
F = lambda n, v: CO + {'vendor': 'vendor_equinox_612_camx_v1.img', 'boot': 'boot_camx_v2.img' if v == 'camx2' else 'boot_camx_v1.img'}[n] if v.startswith('camx') else O + {'vendor': f'vendor_equinox_612_kgsl_{v}.img', 'boot': f'boot_kgsl_{v}.img'}[n]
modo = sys.argv[1] if len(sys.argv) > 1 else ''; partes = sys.argv[2:] or ['vendor', 'boot']   # boot por ultimo
if modo not in ('', *H) or len(sys.argv) > 3 or not set(partes) <= {'vendor', 'boot'}: sys.exit(__doc__)
for v in H:
    for n in DEV:
        if sha(F(n, v)) != H[v][n]: sys.exit(f'ERRO: {F(n, v)} mudou no PC')
T = {v: {n: os.path.getsize(F(n, v)) for n in DEV} for v in H}
assert len({T[v]['vendor'] for v in H}) == 1 and T['camx']['vendor'] % 4096 == 0
cl = {open(F('boot', v), 'rb').read(576)[64:] for v in H}; assert len(cl) == 1 and b'msm_kgsl.enable=1' in cl.pop(), 'cmdline do boot mudou'
print('PC: v3 e v4 (volta) e camx com o sha256 certo; mesma cmdline nos tres boots')
try: est = adb('get-state')
except Queda as e: sys.exit(f'ERRO: sem tablet: {e}. Nada foi gravado.')
if est == 'device':
    if modo: sys.exit('ERRO: gravar so pelo recovery (Advanced > Enable ADB). Nada foi gravado.')
    raiz = sh; sh = lambda c, t=180: raiz("su -c '" + c + "'", t)
elif est != 'recovery': sys.exit(f'ERRO: estado {est}. Nada foi gravado.')
if not sh('id').startswith('uid=0'): sys.exit('ERRO: sem root. Nada foi gravado.')
if not sh('getprop ro.boot.bootloader').startswith('T500'): sys.exit('ERRO: nao e o SM-T500. Nada foi gravado.')
PT = {n: int(sh(f'blockdev --getsize64 {d}')) for n, d in DEV.items()}
for n in DEV:
    if PT[n] < max(T[v][n] for v in H): sys.exit(f'ERRO: {n} nao cabe. Nada foi gravado.')
bat = int(sh('cat /sys/class/power_supply/battery/capacity') or 0)
def atual():
    r = {}
    for n in DEV:
        lido = {}   # o boot de cada versao tem um tamanho
        for v in H:
            if T[v][n] not in lido: lido[T[v][n]] = tenta(lambda: le(DEV[n], 0, T[v][n]))
        r[n] = next((v for v in H if H[v][n] == lido[T[v][n]]), 'desconhecido ' + next(iter(lido.values()))[:16])
    return r
at = atual(); print(f'tablet: {est}, SM-T500, bateria {bat}%, tamanhos ok | agora: vendor {at["vendor"]}, boot {at["boot"]}')
if not modo: sys.exit('Conferido. Nada foi gravado.')
if bat < 30: sys.exit('ERRO: bateria abaixo de 30%. Nada foi gravado.')
tenta(lambda: sh('for m in /mnt/system /system_root /system /vendor /product /odm; do umount $m 2>/dev/null; done; true'))
if sh('grep -c " /vendor " /proc/mounts || true') != '0': sys.exit('ERRO: o vendor segue montado. Nada foi gravado.')
os.makedirs(V, exist_ok=True)
with tempfile.TemporaryDirectory(dir=C) as td:
    tmp = os.path.join(td, 'c')
    for n in DEV:   # o que esta la e nao e conhecido ganha copia antes
        if n in partes and at[n].startswith('desconhecido'):
            p = f'{V}\\{n}_antes_do_{modo}_{at[n][-16:]}.img'
            if not os.path.exists(p):
                with open(p + '.parte', 'wb') as o:
                    for off in range(0, PT[n], CH): o.write(tenta(lambda: copia(DEV[n], off, min(CH, PT[n] - off), tmp)))
                if tenta(lambda: sh(f'sha256sum {DEV[n]}', 300))[:64] != sha(p + '.parte'): sys.exit(f'ERRO: a copia de {n} nao confere. Nada foi gravado.')
                os.rename(p + '.parte', p)
            print('copia guardada:', p)
    for n in ('vendor', 'boot'):
        if n not in partes: continue
        with open(F(n, modo), 'rb') as f:
            off = 0
            while b := f.read(CH): tenta(lambda: grava(DEV[n], off, b, tmp)); off += len(b)
        if tenta(lambda: le(DEV[n], 0, T[modo][n])) != H[modo][n]: sys.exit(f'ERRO: leitura de volta de {n} diferente. NAO reinicie; rode de novo.')
        print('gravado e lido de volta:', n, modo)
tenta(lambda: sh('rm -f /tmp/c.img; sync')); at = atual(); print(f'final: vendor {at["vendor"]}, boot {at["boot"]}')
if at['vendor'][:4] != at['boot'][:4]: print('aviso: vendor e boot de versoes diferentes')
print('Reiniciar pela tela do recovery (Reboot system now).')
