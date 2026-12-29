"""Gathers the small offline compiler that goes inside the package.

It is the GCC of MSYS2 UCRT64, the same one that builds the program, reduced to
what the launcher calls to compile the player's game: cc1plus (the C++ compiler
proper), as and ld (GNU binutils), their DLLs, and the few headers the
translated code includes. The files are copied unchanged. package.py calls it.
"""
import hashlib, os, re, shutil, subprocess, sys, tempfile
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
import ambiente

FONTES = ('runtime_arm.h', 'runtime_fast_memory.h', 'native_program.h', 'mp2k_native.h', 'game_module.h')


def dlls(programas, destino, binario, sistema=()):
    """Copies every DLL the programs need, except the ones that belong to Windows."""
    fila, feitas = list(programas), set()
    for n in sistema:
        if (binario / n).is_file(): shutil.copyfile(binario / n, destino / n); feitas.add(n.lower()); fila.append(destino / n)
    while fila:
        r = subprocess.run([str(binario / 'objdump.exe'), '-p', str(fila.pop())], capture_output=True, text=True, errors='replace')
        if r.returncode: sys.exit('objdump failed: ' + r.stderr.strip())
        for d in re.findall(r'DLL Name: (\S+)', r.stdout):
            if d.lower() not in feitas and (binario / d).is_file():
                feitas.add(d.lower()); shutil.copyfile(binario / d, destino / d); fila.append(destino / d)
    return sorted(feitas)


def origem(destino, prefixo):
    """SOURCES.txt: which MSYS2 package each file came from, its license and where its source is (GPL-3.0, section 6d)."""
    donos = {}
    for d in (prefixo.parent / 'var/lib/pacman/local').glob('mingw-w64-ucrt-x86_64-*'):
        lista = (d / 'files').read_text('utf-8', 'replace').splitlines()
        campo = re.split(r'\n*%([A-Z]+)%\n', (d / 'desc').read_text('utf-8', 'replace')); campo = dict(zip(campo[1::2], campo[2::2]))
        for f in lista:
            if f.startswith('ucrt64/') and not f.endswith('/'): donos.setdefault(f, campo)
    achados = {}
    for f in destino.rglob('*'):
        if not f.is_file(): continue
        for c in donos:
            if c.endswith('/' + f.name) and (prefixo.parent / c).is_file() and (prefixo.parent / c).stat().st_size == f.stat().st_size:
                p = donos[c]; achados[p['NAME'].strip()] = (p['VERSION'].strip(), p['BASE'].strip(), ' / '.join(p.get('LICENSE', '?').split('\n')).strip(' /').replace('spdx:', '')); break
    if not any(n.endswith('-gcc') for n in achados) or not any(n.endswith('-binutils') for n in achados): sys.exit('could not tell which MSYS2 packages the compiler came from')
    t = ['This folder has unmodified files from the MSYS2 packages below (GCC, GNU binutils and their libraries).',
         'They are separate programs, under their own licenses; the texts are in ../licenses.', 'The complete corresponding source of each one, with the build scripts, can be downloaded free of charge at:', '']
    for n, (v, base, lic) in sorted(achados.items()): t += ['%s %s' % (n.removeprefix('mingw-w64-ucrt-x86_64-'), v), '  license: ' + lic, '  source:  https://repo.msys2.org/mingw/sources/%s-%s.src.tar.zst' % (base, v)]
    t += ['', 'gba_recompile.exe, libengine.dll.a, gba_bios.toml and engine/ belong to this project (see ../LICENSE).', '']
    (destino / 'SOURCES.txt').write_text('\n'.join(t), 'utf-8', newline='\n')
    return achados


def testa(destino):
    """Compiles and links nothing but the glue file, with nothing else in PATH: the folder must be enough by itself."""
    r = os.environ.get('SystemRoot', 'C:/Windows'); amb = dict(SystemRoot=r, PATH=r + '\\System32;' + r)
    with tempfile.TemporaryDirectory(prefix='compiler-test-') as t:
        t = Path(t); amb.update(TEMP=str(t), TMP=str(t)); c = destino / 'engine/src'
        for cmd in ([destino / 'cc1plus.exe', '-quiet', '-nostdinc', '-O2', '-march=x86-64', '-std=gnu++20', '-DNDEBUG', '-DGBARECOMP_GAME_MODULE_CODE=1', '-DGBARECOMP_FAST_MEMORY=1', '-DGBARECOMP_GAME_MODULE_KEY="test"',
                     *[x for d in ('include/c++', 'include/c++/target', 'include/gcc', 'include') for x in ('-isystem', destino / d)], *['-I' + str(c / d) for d in ('armv4t', 'gba', 'runtime')],
                     c / 'runtime/game_module_glue.cpp', '-o', t / 'x.s'], [destino / 'as.exe', '-o', t / 'x.o', t / 'x.s'], [destino / 'ld.exe', '-r', '-o', t / 'y.o', t / 'x.o']):
            q = subprocess.run([str(x) for x in cmd], cwd=t, env=amb, capture_output=True, text=True, errors='replace')
            if q.returncode: sys.exit('the portable compiler does not work alone: %s %X\n%s' % (Path(cmd[0]).name, q.returncode & 0xFFFFFFFF, q.stderr[-1500:]))


def monta(build, destino):
    b = ambiente.compilador(); amb = ambiente.com_compilador(); motor = ambiente.MOTOR
    def gcc(*a): return subprocess.run([str(b / 'g++.exe'), *a], env=amb, capture_output=True, text=True, check=True).stdout.strip()
    versao, alvo = gcc('-dumpfullversion'), gcc('-dumpmachine')
    if destino.exists(): shutil.rmtree(destino)
    destino.mkdir(parents=True)
    programas = [Path(gcc('-print-prog-name=cc1plus')), b / 'as.exe', b / 'ld.exe', build / 'gbarecomp_build/gba_recompile.exe']
    for p in programas:
        p = p if p.suffix else p.with_suffix('.exe')
        if not p.is_file(): sys.exit('missing: %s' % p)
        shutil.copyfile(p, destino / p.name)
    # The recompiler and the engine carry their symbol tables; they are not needed to run.
    subprocess.run([str(b / 'strip.exe'), str(destino / 'gba_recompile.exe')], env=amb, check=True)
    libs = dlls([destino / Path(p).with_suffix('.exe').name for p in programas], destino, b)
    shutil.copyfile(build / 'libengine.dll.a', destino / 'libengine.dll.a')
    shutil.copyfile(motor / 'bios/gba_bios.toml', destino / 'gba_bios.toml')
    # Headers: exactly the ones the preprocessor opens for the translated code.
    cola = motor / 'src/runtime/game_module_glue.cpp'
    sonda = '\n'.join('#include "%s"' % f for f in FONTES) + '\n#include <cstdint>\n'
    pastas = [motor / 'src' / d for d in ('armv4t', 'gba', 'runtime')]
    r = subprocess.run([str(b / 'g++.exe'), '-M', '-march=x86-64', '-O2', '-std=gnu++20', '-DNDEBUG', '-DGBARECOMP_GAME_MODULE_CODE=1', '-DGBARECOMP_FAST_MEMORY=1',
                        *['-I' + str(p) for p in pastas], '-x', 'c++', '-'], input=sonda, env=amb, capture_output=True, text=True, cwd=motor / 'src/runtime')
    if r.returncode: sys.exit('could not list the headers: ' + r.stderr)
    lista = [Path(x.replace('\\ ', ' ')) for x in re.split(r'(?<!\\)\s+', r.stdout.replace('\\\n', ' ').partition(':')[2].strip()) if x and x != '-']
    raiz_gcc = Path(gcc('-print-file-name=include')).resolve()
    cpp = next((p for p in (b.parent / 'include/c++' / versao, raiz_gcc.parent / 'include/c++') if p.is_dir()), None)
    if not cpp: sys.exit('the C++ headers of GCC %s were not found' % versao)
    regras = [(cpp / alvo, 'include/c++/target'), (cpp, 'include/c++'), (raiz_gcc, 'include/gcc'), (b.parent / 'include', 'include'), (motor, 'engine')]
    regras = [(p.resolve(), d) for p, d in regras]; copiados = 0
    for f in lista:
        f = (f if f.is_absolute() else motor / 'src/runtime' / f).resolve()
        for p, d in regras:
            if p in f.parents:
                q = destino / d / f.relative_to(p); q.parent.mkdir(parents=True, exist_ok=True); shutil.copyfile(f, q); copiados += 1; break
        else: sys.exit('a header from an unexpected place: %s' % f)
    shutil.copyfile(cola, destino / 'engine/src/runtime' / cola.name)
    # Everything that changes the compiled result is part of the version the launcher checks.
    soma = hashlib.sha256()
    for p in sorted(x for x in destino.rglob('*') if x.is_file()): soma.update(p.relative_to(destino).as_posix().encode() + b'\0' + hashlib.sha256(p.read_bytes()).digest())
    (destino / 'version.txt').write_text('GCC %s, target %s\n%s\n' % (versao, alvo, soma.hexdigest()), newline='\n')
    origem(destino, b.parent); testa(destino)
    print('compiler: GCC %s, %d headers, %d DLLs, %.1f MB' % (versao, copiados, len(libs), sum(p.stat().st_size for p in destino.rglob('*') if p.is_file()) / 1e6))


if __name__ == '__main__':
    if len(sys.argv) != 3: sys.exit(__doc__)
    monta(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve())
