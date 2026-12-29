"""Checks that a folder, a zip or the repository carries nothing that must not be published.

    python tools/audit.py PATH [PATH ...]

Always checked: forbidden file types (ROMs, BIOS, patches, saves, translated
code), the known ROM, BIOS and mod files by hash, packed executables and
personal paths. A git repository has every version in its history checked too.
When your own ROM, BIOS and mod are available (see ambiente.py) it also looks
for raw pieces of them, 48 bytes or longer, inside every file. Exits with 1 on
any finding.
"""
import hashlib, os, re, subprocess, sys, tempfile, zipfile
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
import ambiente

PROIBIDOS = re.compile(r'(?i)\.(gba|agb|gbc?|nds|bps|ips|ups|xdelta|srm|sav|state\d*|ss\d|gcda|gcno|paired|rom|7z|rar)$|(^|/)(rom|bios)\.cfg$|(^|/)gba_bios[^/]*\.(bin|rom)$|(^|/)(config|input|keybinds|launcher-window|local)\.ini$|(^|/)recompiled_\d+\.cpp$|(^|/)bios_recompiled\.cpp$|(^|/)bios_dispatch_table\.cpp$|(^|/)local/')
PESSOAL = re.compile(rb'(?i)[a-z]:[/\\]{1,2}users[/\\]{1,2}(?!public|runner|someone|you|name|\.\.\.|<)[\w.-]+|/home/(?!runner|user|someone|you)[\w.-]+/')
B = 24                                     # block; a run of 2*B-1 bytes always holds an aligned one


def blocos(dado):
    r = set()
    for i in range(0, len(dado) - B, B):
        b = dado[i:i + B]
        if len(set(b)) > 6 and len({(y - x) & 255 for x, y in zip(b, b[1:])}) > 6: r.add(b)      # skips fills and counting tables
    return r


def contagem(b):
    """Zeros, fills and plain counting (0, 1, 2, 3... in 1, 2 or 4 bytes) exist in any program and are nobody's data."""
    return any(len({(y - x) & 255 for x, y in zip(b, b[n:])}) <= 2 for n in (1, 2, 4))


def procura(x):
    caminho, ini, fim, fontes = x
    with open(caminho, 'rb') as f: f.seek(ini); d = f.read(fim - ini + 96)
    achados = []; i, n = 0, min(fim - ini, len(d) - B)
    while i < n:
        b = d[i:i + B]
        if b in COMUM:
            for nome, f in FONTES:
                o = f.find(b)
                while o >= 0:
                    e = 0
                    while i + e < len(d) and o + e < len(f) and d[i + e] == f[o + e]: e += 1
                    c = 0
                    while c < i and c < o and d[i - c - 1] == f[o - c - 1]: c += 1
                    if e + c >= 48 and not contagem(d[i - c:i + e]): achados.append((ini + i - c, e + c, nome, o - c)); i += e; break
                    o = f.find(b, o + 1)
        i += 1
    return achados


COMUM, FONTES = set(), []


def prepara(arquivos):
    global COMUM, FONTES
    FONTES = [(n, Path(p).read_bytes()) for n, p in arquivos]
    for _, f in FONTES: COMUM |= blocos(f)


def lista(raiz):
    if (raiz / '.git').exists():
        q = subprocess.run(['git', '-C', str(raiz), 'ls-files', '-co', '--exclude-standard'], capture_output=True, text=True, encoding='utf8')
        return [raiz / l for l in q.stdout.splitlines() if (raiz / l).is_file()]
    return [p for p in raiz.rglob('*') if p.is_file()]


def historico(raiz, destino):
    """Every version of every file in every commit, one file each, so they can be searched like the rest."""
    ids = subprocess.run(['git', '-C', str(raiz), 'rev-list', '--objects', '--all', '--reflog'], capture_output=True, text=True, encoding='utf8', check=True).stdout.splitlines()
    q = subprocess.run(['git', '-C', str(raiz), 'cat-file', '--batch'], input='\n'.join(l.split(' ')[0] for l in ids).encode() + b'\n', capture_output=True, check=True).stdout
    at, nomes = 0, {}
    for l in ids:
        fim = q.index(b'\n', at); quem, tipo, tamanho = q[at:fim].split(b' '); at = fim + 1; n = int(tamanho)
        if tipo == b'blob': (destino / quem.decode()).write_bytes(q[at:at + n]); nomes[quem.decode()] = l.partition(' ')[2]
        at += n + 1
    return nomes


def confere(raiz, nome, fontes, nomes=None):
    erros, arqs = [], lista(raiz)
    total = sum(p.stat().st_size for p in arqs); grandes = []
    for p in arqs:
        r = p.relative_to(raiz).as_posix(); d = p.read_bytes()
        if nomes: r = nomes[r] + ' (history)'
        if PROIBIDOS.search(r.removesuffix(' (history)')) and not r.startswith('recomp-ui/keybinds.ini'): erros.append('forbidden file: ' + r)
        if hashlib.sha256(d).hexdigest() in (ambiente.ROM_SHA256, ambiente.BIOS_SHA256, ambiente.PATCHED_SHA256, ambiente.MOD_SHA256): erros.append('ROM, BIOS or mod: ' + r)
        if d[:2] == b'MZ' and (b'UPX0' in d[:4096] or b'UPX!' in d[:4096]): erros.append('packed executable: ' + r)
        m = PESSOAL.search(d)
        if m: erros.append('personal path in %s: %s' % (r, m.group()[:60]))
        for i in range(0, len(d), 8 << 20): grandes.append((str(p), i, min(len(d), i + (8 << 20)), None))
    if fontes:
        with ProcessPoolExecutor(max(2, (os.cpu_count() or 4) - 4), initializer=prepara, initargs=(fontes,)) as ex:
            for x, a in zip(grandes, ex.map(procura, grandes, chunksize=1 if len(grandes) < 60 else 32)):
                erros += ['%d raw bytes of the %s (0x%X) in %s at 0x%X' % (n, q, o, (nomes or {}).get(Path(x[0]).name) or Path(x[0]).relative_to(raiz).as_posix(), i) for i, n, q, o in a]
    print('%s: %d files, %.1f MB, %s' % (nome, len(arqs), total / 1e6, 'raw search for ' + ', '.join(n for n, _ in fontes) if fontes else 'no ROM or BIOS here, raw search skipped'))
    for e in erros[:60]: print('  PROBLEM', e)
    print('  %s' % ('%d problem(s)' % len(erros) if erros else 'clean'))
    return not erros


def main():
    fontes = []
    for n, f in (('ROM', ambiente.rom), ('BIOS', ambiente.bios), ('mod', ambiente.mod)):
        try: fontes.append((n, str(f())))
        except SystemExit: pass
    com = Path(tempfile.gettempdir()) / ('audit-%d.tmp' % os.getpid())
    if {'ROM', 'mod'} <= {n for n, _ in fontes}:
        from build import aplica_bps
        com.write_bytes(aplica_bps(*(Path(dict(fontes)[n]).read_bytes() for n in ('ROM', 'mod')))); fontes.append(('ROM with the mod', str(com)))
    try: ok = todos(fontes)
    finally: com.unlink(missing_ok=True)
    sys.exit(0 if ok else 1)


def todos(fontes):
    ok = True
    for x in map(Path, sys.argv[1:] or [ambiente.RAIZ]):
        if x.is_file():
            with tempfile.TemporaryDirectory() as t:
                with zipfile.ZipFile(x) as z:
                    if z.testzip(): sys.exit('damaged zip: %s' % x)
                    z.extractall(t)
                ok &= confere(Path(t), x.name, fontes)
        else:
            x = x.resolve(); ok &= confere(x, x.name, fontes)
            if (x / '.git').exists():
                with tempfile.TemporaryDirectory() as t:
                    nomes = historico(x, Path(t))
                    if nomes: ok &= confere(Path(t), x.name + ', whole git history', fontes, nomes)
    return ok


if __name__ == '__main__': main()
