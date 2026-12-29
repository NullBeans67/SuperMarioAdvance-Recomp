"""Um jogador desde a abertura: duas versoes do jogo mostram a mesma imagem e tocam o mesmo som?

  py -B um_jogador.py EXE_A EXE_B PASTA [--modo original|mod]

Roteiro 'mb' entra no Mario Bros.; 'smb2' entra no Super Mario Bros. 2. Janela oculta e sem som.
"""
import argparse, hashlib, os, shutil, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent.parent)); import ambiente
QUIETO = dict(SDL_AUDIODRIVER='dummy', GBARECOMP_WINDOW_HIDDEN='1', SDL_JOYSTICK_HIDAPI='0', SDL_XINPUT_ENABLED='0', SDL_JOYSTICK_RAWINPUT='0',
              SDL_DIRECTINPUT_ENABLED='0', SDL_JOYSTICK_WGI='0', SDL_JOYSTICK_GAMEINPUT='0', SMA_TRADUCAO='1')
Q = 3600


def roteiro(nome):
    L = ['0 -']
    def t(f, k, n=6): L.extend(['%d %s' % (f, k), '%d -' % (f + n)])
    if nome == 'mb': t(1000, 'A'); t(1450, 'A'); t(1700, 'RIGHT'); g = range(1780, 2300, 60); f = 2320     # Escolha o Jogo: o cano
    else: g = range(1000, 1700, 60); f = 1720
    for x in g: t(x, 'A')
    passos = [('RIGHT', 40), ('RIGHT+A', 20), ('LEFT', 50), ('LEFT+A', 20), ('A', 12), ('RIGHT+B', 40)]; i = 0
    while f < Q: L.append('%d %s' % (f, passos[i % 6][0])); f += passos[i % 6][1]; i += 1
    return '\n'.join(L) + '\n'


def roda(x):
    exe, lado, nome, view, pasta = x
    d = pasta / ('%s-%d-%s' % (nome, view, lado)); d.mkdir(parents=True, exist_ok=True)
    (d / 'r.txt').write_text(roteiro(nome))
    x = ambiente.pasta_de_jogo(exe, d, MODO)          # pasta propria: nada do jogador e lido nem gravado
    e = dict(os.environ) if (exe.parent / 'libstdc++-6.dll').is_file() else ambiente.com_compilador(); e.update(QUIETO); e['GBARECOMP_VSYNC'] = '0'
    r = subprocess.run([str(x), '--no-launcher', '--rom', str(ambiente.rom()), '--bios', str(ambiente.bios()), '--window', '--volume', '0', '--uncapped', '--save', str(d / 's.sav'), '--view-width', str(view),
        '--capture-size', '320x180' if view > 240 else '240x160', '--input-script', str(d / 'r.txt'), '--exit-at-frame', str(Q), '--capture-out', str(d / 'q'),
        '--capture-from', '1', '--capture-every', '10', '--capture-format', 'ppm', '--capture-wav', str(d / 'som.wav')], cwd=d, env=e, capture_output=True, timeout=100)
    return d, r.returncode, {p.name: hashlib.md5(p.read_bytes()).hexdigest() for p in (d / 'q').glob('*.ppm')}, hashlib.md5((d / 'som.wav').read_bytes()).hexdigest()


p = argparse.ArgumentParser(); p.add_argument('a'); p.add_argument('b'); p.add_argument('pasta'); p.add_argument('--modo', default='mod')
a = p.parse_args(); MODO = a.modo; casos = [(n, v) for n in ('mb', 'smb2') for v in (320, 240)]
with ThreadPoolExecutor(4) as ex:
    r = list(ex.map(roda, [(Path(e).resolve(), l, n, v, Path(a.pasta).resolve()) for n, v in casos for e, l in ((a.a, 'a'), (a.b, 'b'))]))
for i, (n, v) in enumerate(casos):
    x, y = r[2 * i], r[2 * i + 1]; dif = sorted(k for k in x[2] if x[2][k] != y[2].get(k))
    print('%s %d: quadros=%d (unicos %d) diferentes=%d som igual=%s saidas=%s/%s' % (n, v, len(x[2]), len(set(x[2].values())), len(dif), x[3] == y[3], x[1], y[1]), dif[:3])
