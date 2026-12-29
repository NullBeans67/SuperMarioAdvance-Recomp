"""Builds the port from source on Windows (MSYS2 UCRT64: gcc, cmake, ninja, SDL2, python).

    python tools/build.py                    the launcher, the engine and the recompiler. Needs no ROM and no BIOS
    python tools/package.py                  then makes the offline package out of them

What is published is only that: the game itself is compiled by the launcher, on
the player's PC, from the player's own files.

    python tools/build.py --game-inside [--pgo]

is for your own use: it puts YOUR copy of the game, with the optional mod, inside
one program (roms/ or SMA_ROM, SMA_BIOS and SMA_MOD), optimized with a training
run if you ask. That program is derived from the originals and must never be
published.
"""
import argparse, os, re, shutil, subprocess, sys, tempfile, time
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
import ambiente
from ambiente import ALVO, RAIZ

QUADROS = 420
MUDO = dict(SDL_AUDIODRIVER='dummy', GBARECOMP_WINDOW_HIDDEN='1', GBARECOMP_VSYNC='0', SDL_JOYSTICK_HIDAPI='0', SDL_XINPUT_ENABLED='0',
            SDL_JOYSTICK_RAWINPUT='0', SDL_DIRECTINPUT_ENABLED='0', SDL_JOYSTICK_WGI='0', SDL_JOYSTICK_GAMEINPUT='0')


def crc32(b):
    import zlib
    return zlib.crc32(b) & 0xFFFFFFFF


def aplica_bps(rom, p):
    """BPS patch, the same steps the game performs in memory (src/main.cpp, apply_bps)."""
    le = lambda o: int.from_bytes(p[o:o + 4], 'little')
    fim = len(p) - 12; at = 4
    if p[:4] != b'BPS1' or crc32(rom) != le(fim): raise SystemExit('the patch does not match this ROM')
    def numero():
        nonlocal at
        v, e = 0, 1
        while True:
            x = p[at]; at += 1; v += (x & 0x7F) * e
            if x & 0x80: return v
            e <<= 7; v += e
    numero(); tamanho = numero(); n = numero(); at += n
    saida, da_rom, da_saida = bytearray(), 0, 0
    while at < fim:
        a = numero(); n = (a >> 2) + 1; tipo = a & 3
        if tipo == 0: o = len(saida); saida += rom[o:o + n]
        elif tipo == 1: saida += p[at:at + n]; at += n
        else:
            r = numero(); d = -(r >> 1) if r & 1 else r >> 1
            if tipo == 2: da_rom += d; saida += rom[da_rom:da_rom + n]; da_rom += n
            else:
                da_saida += d
                for _ in range(n): saida.append(saida[da_saida]); da_saida += 1
    if len(saida) != tamanho or crc32(saida) != le(fim + 4): raise SystemExit('the patched image is not the expected one')
    return bytes(saida)


def roda(cmd, amb, log):
    cmd = [shutil.which(str(cmd[0]), path=amb['PATH']) or cmd[0], *cmd[1:]]      # the one of MSYS2, even when Windows finds another first
    with open(log, 'a', encoding='utf-8', errors='replace') as f:
        p = subprocess.Popen([str(c) for c in cmd], env=amb, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding='utf-8', errors='replace')
        ultimas = []; visto = 0
        for l in p.stdout:
            f.write(l); ultimas = (ultimas + [l])[-30:]
            if re.match(r'\[\d+/\d+\]', l) and time.time() - visto > 5: print('  ' + l.split(' ')[0], flush=True); visto = time.time()
        if p.wait(): sys.exit(''.join(ultimas) + '\nBuild failed. Full log: %s' % log)


def roteiro(quadros):
    """Runs, jumps, turns, digs and tries doors."""
    L, f, i = ['0 -'], 10, 0
    passos = [('RIGHT+B', 50), ('RIGHT+B+A', 25), ('RIGHT+B', 30), ('RIGHT+A', 30), ('UP', 4), ('-', 6), ('RIGHT+B', 60), ('B', 8), ('DOWN', 10),
              ('DOWN+B', 8), ('LEFT+B', 40), ('LEFT+B+A', 25), ('UP', 4)]
    while f < quadros: L.append('%d %s' % (f, passos[i % 13][0])); f += passos[i % 13][1]; i += 1
    return '\n'.join(L) + '\n'


def treina(bld, rom, bios, amb):
    """Plays by itself, hidden and silent: from power-on, from any tools/pgo/*.state you saved, and four network matches."""
    for g in bld.rglob('*.gcda'): g.unlink()
    d = Path(tempfile.mkdtemp(prefix='pgo-', dir=bld)); x = d / 'jogo.exe'; shutil.copyfile(bld / (ALVO + '.exe'), x)
    shutil.copyfile(RAIZ / 'game.toml', d / 'game.toml'); (d / 'patches').mkdir(); shutil.copyfile(ambiente.mod(), d / 'patches/SMAFIXMUSIC.bps')
    (d / 'r.txt').write_text(roteiro(QUADROS))
    for l in ('mb', 'smb2'): (d / (l + '.txt')).write_text(abertura(l))
    estados = sorted((RAIZ / ambiente.AQUI.name / 'pgo').glob('*.state'))
    rodadas = [(None, v, d / (l + '.txt'), 3600) for l in ('mb', 'smb2') for v in (320, 240)]
    rodadas += [(e, 320, d / 'r.txt', QUADROS) for e in estados] + [(e, 240, d / 'r.txt', QUADROS) for e in estados[::4]]
    for i, (e, v, r, n) in enumerate(rodadas, 1):
        cmd = [x, '--no-launcher', '--rom', rom, '--bios', bios, '--window', '--volume', '0', '--uncapped', '--save', d / 's.sav', '--view-width', v,
               '--capture-size', '1920x1080', '--input-script', r, '--exit-at-frame', n] + (['--load-state', e] if e else [])
        q = subprocess.run([str(c) for c in cmd], cwd=d, env=dict(amb, **MUDO), capture_output=True, timeout=600)
        if q.returncode: sys.exit('training failed: %s\n%s' % (e or r.name, q.stderr.decode('utf8', 'replace')[-2000:]))
        print('  training %d/%d' % (i, len(rodadas)), flush=True)
    shutil.rmtree(d, ignore_errors=True)
    quatro = ('--jogadores', '4'); passos = [('multi', '--quadros', '2160')]
    for m in ('classic1', 'battle1'): passos += [(m, '--de', 'multi', '--quadros', '900'), ('jogo', '--de', m, '--saida', 'treino', '--quadros', '900')]
    passos += [('multi', *quatro, '--saida', 'multi4', '--quadros', '1980'), ('battle1', *quatro, '--de', 'multi4', '--saida', 'battle4', '--quadros', '900'),
               ('jogo', *quatro, '--de', 'battle4', '--saida', 'treino4', '--quadros', '600')]
    for i, p in enumerate(passos, 1):
        q = subprocess.run([sys.executable, '-B', str(ambiente.AQUI / 'multiplayer/prova.py'), 'roteiro', *p, '--exe', str(bld / (ALVO + '.exe'))],
                           env=dict(amb, PROVAS=str(bld / 'treino-rede')), capture_output=True, text=True, encoding='utf8', errors='replace')
        if q.returncode or 'IGUAL em todos' not in q.stdout: sys.exit('network training failed: %s\n%s' % (p[0], (q.stdout + q.stderr)[-2000:]))
        print('  network training %d/%d' % (i, len(passos)), flush=True)


def abertura(jogo, Q=3600):
    """From power-on into Mario Bros. (mb) or Super Mario Bros. 2 (smb2)."""
    L = ['0 -']
    def t(f, k, n=6): L.extend(['%d %s' % (f, k), '%d -' % (f + n)])
    if jogo == 'mb': t(1000, 'A'); t(1450, 'A'); t(1700, 'RIGHT'); g = range(1780, 2300, 60); f = 2320
    else: g = range(1000, 1700, 60); f = 1720
    for x in g: t(x, 'A')
    passos = [('RIGHT', 40), ('RIGHT+A', 20), ('LEFT', 50), ('LEFT+A', 20), ('A', 12), ('RIGHT+B', 40)]; i = 0
    while f < Q: L.append('%d %s' % (f, passos[i % 6][0])); f += passos[i % 6][1]; i += 1
    return '\n'.join(L) + '\n'


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument('--build', type=Path, default=ambiente.BUILD); a.add_argument('--jobs', type=int, default=max(2, (os.cpu_count() or 4) - 2))
    a.add_argument('--pgo', action='store_true'); a.add_argument('--reuse-training', action='store_true'); a.add_argument('--game-inside', action='store_true')
    a.add_argument('--target', action='append', default=[]); a = a.parse_args(); t = time.time()
    bld = a.build.resolve(); bld.mkdir(parents=True, exist_ok=True); log = bld / 'build.log'; log.unlink(missing_ok=True)
    amb = ambiente.com_compilador()
    cfg = ['cmake', '-G', 'Ninja', '-S', RAIZ, '-B', bld, '-DCMAKE_BUILD_TYPE=Release', '-DCMAKE_C_COMPILER=gcc', '-DCMAKE_CXX_COMPILER=g++', '-DGBARECOMP_PLAYER_BUILD=ON',
           '-DGBARECOMP_BUILD_JOBS=%d' % a.jobs]
    if a.pgo and not a.game_inside: sys.exit('--pgo needs --game-inside')
    cfg += ['-DGBARECOMP_GAME_MODULE=' + ('OFF' if a.game_inside else 'ON')]
    if a.game_inside:
        rom, bios = ambiente.rom(), ambiente.bios(); alvo = bld / 'rom-com-patch.gba'
        if not alvo.is_file() or ambiente.sha256(alvo) != ambiente.PATCHED_SHA256:
            alvo.write_bytes(aplica_bps(rom.read_bytes(), ambiente.mod().read_bytes()))
        if ambiente.sha256(alvo) != ambiente.PATCHED_SHA256: sys.exit('the patched image is not the expected one')
        cfg += ['-DGBARECOMP_GAME_CODE=ON', '-DGBARECOMP_ROM=' + alvo.as_posix(), '-DGBARECOMP_BIOS=' + bios.as_posix()]
    if a.pgo: amb['CCACHE_DISABLE'] = '1'
    def etapa(modo):
        print({'off': 'building', 'generate': 'building the training version', 'use': 'building the final version'}[modo], flush=True)
        roda(cfg + ['-DGBARECOMP_PGO=' + modo], amb, log)
        roda(['cmake', '--build', bld, '--parallel', a.jobs] + [y for x in a.target or ([ALVO] if a.game_inside else [ALVO + '_program', 'gba_recompile']) for y in ('--target', x)], amb, log)
    if a.pgo:
        if not (a.reuse_training and any(bld.rglob('*.gcda'))): etapa('generate'); treina(bld, rom, bios, amb)
        etapa('use')
    else: etapa('off')
    print('done in %.0f s: %s' % (time.time() - t, bld / (ALVO + '.exe')))


if __name__ == '__main__': main()
