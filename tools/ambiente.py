"""Where the tools find things. No path of any particular computer lives here.

Every value may come from, in this order:
  1. an environment variable (SMA_ROM, SMA_BIOS, SMA_MOD, SMA_BUILD, SMA_MSYS2_BIN);
  2. the untracked file "local.ini" beside this script (name = path, one per line);
  3. the project folders: roms/ for your own files, build/ for the build.

ROM, BIOS and the optional mod are recognised by SHA-256, whatever their file names are.
"""
import hashlib, os, shutil, sys
from pathlib import Path

AQUI = Path(__file__).resolve().parent
RAIZ = AQUI.parent
ALVO = 'SuperMarioAdvance1Recomp'
ROM_SHA256 = 'd29dec02caacbf449e2a93c6042258b0669542e102eb0e6fd0eb92a5411e0244'
BIOS_SHA256 = 'fd2547724b505f487e6dcb29ec2ecff3af35a841a77ab2e85fd87350abd36570'
MOD_SHA256 = '930d3a9a574581931258f5c92580c56b96edf54e7e304d140f03ca211ed76b7f'      # the optional mod (.bps), never included
PATCHED_SHA256 = '5c9bca53f66568d2eb13c649d0d3c56ab287b46cf50f8c9ebd554fd2abbe5223'


def sha256(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def _local():
    f, r = AQUI / 'local.ini', {}
    if f.is_file():
        for l in f.read_text('utf-8-sig').splitlines():
            k, s, v = l.partition('=')
            if s and not k.lstrip().startswith(('#', ';')): r[k.strip().upper()] = v.strip()
    return r


def valor(nome, padrao=None):
    v = os.environ.get('SMA_' + nome) or _local().get(nome)
    return Path(v) if v else padrao


def _pasta(*opcoes):
    return next((p for p in opcoes if p.is_dir()), opcoes[0])


MOTOR = _pasta(RAIZ / 'engine', RAIZ.parent / 'gbarecomp')
LAUNCHER = _pasta(RAIZ / 'recomp-ui', RAIZ.parent / 'SuperMarioAdvance1Recomp/recomp-ui')
BUILD = valor('BUILD', RAIZ / 'build')


def _arquivo(nome, digest, tamanho, texto):
    dado = valor(nome)
    for p in [dado] if dado else [p for d in ('roms', 'patches') if (RAIZ / d).is_dir() for p in sorted((RAIZ / d).glob('*'))]:
        if p.is_file() and p.stat().st_size == tamanho and sha256(p) == digest: return p
    sys.exit('%s not found. Put your own %s in roms/, or set SMA_%s to its path.' % (nome, texto, nome))


def rom():
    return _arquivo('ROM', ROM_SHA256, 0x400000, 'clean Super Mario Advance (USA, Europe) dump')


def bios():
    return _arquivo('BIOS', BIOS_SHA256, 0x4000, 'Game Boy Advance BIOS dump (gba_bios.bin)')


def mod():
    return _arquivo('MOD', MOD_SHA256, 11097786, 'copy of the SNES Restoration patch (.bps), from its author\'s page')


def rom_com_mod():
    """The clean ROM with the optional mod applied, as build.py leaves it in the build folder."""
    for d in (BUILD, RAIZ / 'build-ucrt64', RAIZ / 'build-passo2'):
        p = Path(valor('ROM_COM_MOD') or d / 'rom-com-patch.gba')
        if p.is_file() and sha256(p) == PATCHED_SHA256: return p
    sys.exit('rom-com-patch.gba not found in the build folder')


def exe():
    return BUILD / (ALVO + '.exe')


def pasta_de_jogo(programa, d, modo='mod'):
    """A folder of its own for one run: the program, its settings and what it needs, never anything of the player's.

    `programa` is either a program with the game inside or one of the offline package, already prepared
    (local/). In the package's folder `modo` chooses the variant: 'original' or 'mod'."""
    programa = Path(programa).resolve(); origem = programa.parent; d.mkdir(parents=True, exist_ok=True)
    def liga(o, n):
        n.parent.mkdir(parents=True, exist_ok=True); n.unlink(missing_ok=True)
        try: os.link(o, n)
        except OSError: shutil.copyfile(o, n)
    liga(programa, d / 'jogo.exe')
    for f in origem.glob('*.dll'): liga(f, d / f.name)
    shutil.copyfile(RAIZ / 'game.toml', d / 'game.toml')
    if (origem / 'engine.dll').is_file():
        if not (origem / 'local').is_dir(): sys.exit('prepare the package first: ' + str(origem))
        if not (origem / 'local' / (modo + '.dll')).is_file(): sys.exit('this mode is not prepared yet: %s' % modo)
        for f in ('original.dll', 'original.txt', 'mod.dll', 'mod.txt', 'mod.patch'):
            if (origem / 'local' / f).is_file(): liga(origem / 'local' / f, d / 'local' / f)
        liga(origem / 'compiler/version.txt', d / 'compiler/version.txt')
        (d / 'local/mod-choice.txt').write_text('file=mod.bps\nenabled=%d\n' % (modo == 'mod'), 'utf-8')
    else:
        (d / 'patches').mkdir(exist_ok=True); shutil.copyfile(mod(), d / 'patches/SMAFIXMUSIC.bps')
    return d / 'jogo.exe'


def compilador():
    """Folder of the MinGW-w64 UCRT64 programs (g++, cmake, ninja, objdump)."""
    b = valor('MSYS2_BIN')
    if not b:
        g = shutil.which('g++')
        b = Path(g).parent if g else None
    if not b or not (b / 'g++.exe').is_file():
        sys.exit('g++ not found. Run from the "MSYS2 UCRT64" shell, or set SMA_MSYS2_BIN.')
    return b


def com_compilador(amb=None):
    amb = dict(os.environ if amb is None else amb)
    amb['PATH'] = str(compilador()) + os.pathsep + amb.get('PATH', '')
    return amb
