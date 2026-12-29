"""Behaves like somebody who just extracted the package on a clean computer.

    python tools/new_user.py PACKAGE_FOLDER [--out FOLDER] [--only NAME,NAME]

Uses your ROM, BIOS and mod (see ambiente.py) to prepare the right files and the
wrong ones: another region, another game, already patched, cut short, one byte
changed, a zip, two bad BIOS files and bad mods. Each case runs hidden and silent
in a folder of its own, with accents and spaces in its name, in both languages,
and leaves pictures of the launcher in OUT. In all of them PLAY has to stay
locked, because nothing was prepared. Nothing is written in PACKAGE_FOLDER.
"""
import argparse, hashlib, io, os, re, shutil, subprocess, sys, time, zipfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
import ambiente
from build import aplica_bps

a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
a.add_argument('pacote', type=Path); a.add_argument('--out', type=Path, default=ambiente.RAIZ / 'build/new-user'); a.add_argument('--only', default=''); a = a.parse_args()
P = a.pacote.resolve(); S = a.out.resolve(); EXE = 'Super Mario Advance.exe'
A = S / 'arquivos'; shutil.rmtree(S, ignore_errors=True); A.mkdir(parents=True)
rom, bios, mod = ambiente.rom().read_bytes(), ambiente.bios().read_bytes(), ambiente.mod().read_bytes()


def muda(b, em, novo): return b[:em] + novo + b[em + len(novo):]


def cabecalho(b):
    """Recomputes the header check byte, as a genuine dump of that game would have."""
    return muda(b, 0xBD, bytes([-(0x19 + sum(b[0xA0:0xBD])) & 0xFF]))


def zipado(nome='jogo.gba', dado=None):
    m = io.BytesIO()
    with zipfile.ZipFile(m, 'w', zipfile.ZIP_DEFLATED) as z: z.writestr('readme.txt', 'x' * 500); z.writestr(nome, dado or rom[:1 << 20])
    return m.getvalue()


ARQ = dict(certa=('minha cópia limpa.gba', rom), regiao=('Super Mario Advance (Japan).gba', cabecalho(muda(rom, 0xAF, b'J'))),
           outro=('Outro jogo.gba', cabecalho(muda(rom, 0xA0, b'POKEMON EMERBPEE'))), hack=('Super Mario Advance com hack.gba', aplica_bps(rom, mod)),
           cortada=('cortada.gba', rom[:3000000]), corrompida=('corrompida.gba', muda(rom, 0x123456, bytes([rom[0x123456] ^ 1]))), zip=('jogo.zip', zipado()),
           bios=('gba_bios.bin', bios), bios_tam=('gba_bios cortada.bin', bios[:8192]), bios_ruim=('gba_bios modificada.bin', muda(bios, 0x100, bytes([bios[0x100] ^ 1]))),
           mod=('SMAFIXMUSIC.bps', mod), mod_zip=('Super Mario Advance - Restauração.zip', zipado('pasta/SMAFIXMUSIC.bps', mod)), mod_ruim=('modificado.bps', muda(mod, 0x5000, bytes([mod[0x5000] ^ 1]))),
           mod_zip_ruim=('sem nada dentro.zip', zipado('outro.ips', b'PATCH' * 40)), mod_7z=('mod.7z', b"7z\xbc\xaf'\x1c" + mod[:4000]))
for n, b in ARQ.values(): (A / n).write_bytes(b)
C = {k: str(A / n) for k, (n, _) in ARQ.items()}
JOGAR = 'click:1160,702'
CASOS = {
    'vazio': lambda f: ['wait:30', f('grande'), JOGAR, 'wait:30', f('apertou-jogar'), 'size:1040x780', 'wait:30', f('pequena'), 'quit'],
    **{'rom-' + k: (lambda k: lambda f: ['rom:' + C[k], 'wait:30', f('erro'), 'key:escape', 'wait:10', 'bios:' + C['bios'], 'wait:20', JOGAR, 'wait:30', f('fechou')] + (['size:1040x780', 'wait:30', f('fechou-pequena')] if k == 'hack' else []) + ['quit'])(k) for k in ('regiao', 'outro', 'hack', 'cortada', 'corrompida', 'zip')},
    'bios-tamanho': lambda f: ['rom:' + C['certa'], 'wait:20', 'bios:' + C['bios_tam'], 'wait:30', f('erro'), 'key:escape', 'wait:10', JOGAR, 'wait:30', f('fechou'), 'quit'],
    'bios-conteudo': lambda f: ['bios:' + C['bios_ruim'], 'wait:30', f('erro'), 'quit'],
    'so-rom': lambda f: ['rom:' + C['certa'], 'wait:40', f('falta-bios'), JOGAR, 'wait:30', 'quit'],
    'so-bios': lambda f: ['bios:' + C['bios'], 'wait:40', f('falta-rom'), JOGAR, 'wait:30', 'quit'],
    'certo': lambda f: ['rom:' + C['certa'], 'wait:20', 'bios:' + C['bios'], 'wait:60', f('falta-preparar'), 'size:1040x780', 'wait:30', f('falta-preparar-pequena'), 'size:1366x745', 'wait:20', JOGAR, 'wait:30', 'quit'],
    **{k.replace('_', '-'): (lambda k: lambda f: ['rom:' + C['certa'], 'wait:20', 'bios:' + C['bios'], 'wait:20', 'local-mod:' + C[k], 'wait:40', f('mod'), 'key:escape', 'wait:10', JOGAR, 'wait:20', 'quit'])(k) for k in ('mod', 'mod_zip', 'mod_ruim', 'mod_zip_ruim', 'mod_7z')},
}


def caso(x):
    nome, lingua = x; d = S / ('%s (%s) usuário novo ção' % (nome, lingua)); shutil.copytree(P, d, copy_function=os.link)
    (d / 'traducao.ini').write_text('ligada = %d\n' % (lingua == 'pt'), 'utf-8')
    foto = lambda n: 'shot:%s' % (S / ('%s-%s-%s.bmp' % (nome, n, lingua)))
    amb = {k: v for k, v in os.environ.items() if not k.upper().startswith(('GBARECOMP_', 'LNG_', 'RECOMP_', 'SMA_', 'PATH'))}; r = os.environ['SystemRoot']
    amb.update(PATH=r + '\\System32;' + r, LNG_TEST_HIDDEN='1', LNG_SCRIPT=';'.join(['size:1366x745', 'wait:30'] + CASOS[nome](foto)), GBARECOMP_WINDOW_HIDDEN='1', SDL_AUDIODRIVER='dummy')
    t = time.time()
    try: q = subprocess.run([str(d / EXE), '--launcher', '--volume', '0'], cwd=d, env=amb, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=70); cod, log = q.returncode, q.stdout.decode('utf8', 'replace')
    except subprocess.TimeoutExpired as e: cod, log = 'STUCK', (e.stdout or b'').decode('utf8', 'replace')
    (S / ('%s-%s.log' % (nome, lingua))).write_text(log, 'utf-8')
    le = lambda f: (d / f).read_text('utf-8', 'replace').strip() if (d / f).is_file() else ''
    abriu = 'GBA-STAGES' in log or '[audio' in log; aceitou = 'enabled=1' in le('local/mod-choice.txt')
    ok = cod == 0 and (not nome.startswith('rom-') or not le('rom.cfg')) and (not nome.startswith('bios-') or not le('bios.cfg')) and not abriu and aceitou == (nome in ('mod', 'mod-zip')) and not list((d / 'local').glob('*.dll'))
    return nome, lingua, ok, 'exit %s, %.0f s, game started: %s, kept ROM: %s, kept BIOS: %s, mod on: %s' % (cod, time.time() - t, 'yes' if abriu else 'no', bool(le('rom.cfg')), bool(le('bios.cfg')), aceitou)


lista = [(n, l) for n in CASOS if not a.only or n in a.only.split(',') for l in ('pt', 'en')]
with ThreadPoolExecutor(4) as ex: r = list(ex.map(caso, lista))
for n, l, ok, t in r: print('%-4s %-14s %s  %s' % ('ok' if ok else 'BAD', n, l, t))
for f in S.glob('*.bmp'):
    try:
        from PIL import Image
        Image.open(f).convert('RGB').save(f.with_suffix('.png')); f.unlink()
    except ImportError: break
if ambiente.rom().read_bytes() != rom or (A / ARQ['certa'][0]).read_bytes() != rom: sys.exit('BAD: the ROM file was changed')
print('ROM file untouched'); sys.exit(0 if all(x[2] for x in r) else 1)
