"""Makes the offline Windows package: folder, .zip and SHA256SUMS.txt.

    python tools/package.py [--build build] [--out dist]

The package holds the launcher, the recompiler, the engine already compiled and
a small portable compiler. It never holds a ROM, a BIOS, a mod, code made from
them, saves or anybody's settings, and its programs are plain files as the
compiler made them: no UPX, no packer, no obfuscation. The game itself is
compiled by the launcher on the player's PC. This script stops if anything is
missing or if tools/audit.py complains.
"""
import argparse, hashlib, os, re, shutil, subprocess, sys, zipfile
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
import ambiente, compilador
from ambiente import ALVO, RAIZ

EXE = 'Super Mario Advance.exe'
SISTEMA = {'SDL3.dll'}                     # SDL2.dll from MSYS2 opens it by itself, without declaring it
HACK = 'https://www.romhacking.net/hacks/10314/'


def leia_me(versao):
    return '''SUPER MARIO ADVANCE - NATIVE PC PORT %s
Portugues: veja LEIA-ME.txt

THIS PACKAGE HAS NO GAME IN IT. You need two files of your own:
  1. A clean dump of Super Mario Advance (USA, Europe), .gba, 4,194,304 bytes
     SHA-256 %s
  2. The original Game Boy Advance BIOS, gba_bios.bin, 16,384 bytes
     SHA-256 %s

HOW TO PLAY (no internet needed, nothing to install)
  1. Extract the whole folder somewhere you can write to.
  2. Open "%s" and choose the ROM and the BIOS.
  3. Optional: choose a mod file. This hack is recommended:
     %s
  4. Press PREPARE. The launcher compiles the game on your PC, once: about
     5 minutes on a fast PC, 10 to 30 minutes on a modest one.
  5. Press PLAY.
  Your files are never changed. The original ROM and the ROM with the mod are
  prepared separately, once each, and you can switch between them at any time.
  If something goes wrong, the reason is in local\\prepare-log.txt.

SCREEN COLORS AND DISCORD
  Screen colors: raw colors, or the look of each GBA screen, in the launcher
  or in the ESC menu. If Discord is open, your profile shows the level and the
  score; "Show on Discord" in the launcher turns it off.

MULTIPLAYER (2 to 4 players, one PC each)
  Everyone needs this same version and the same mode (all with the original
  ROM, or all with the mod). The connection is encrypted, but players see each
  other's IP address: play with people you trust, and choose a room password on
  shared networks.

Free and non-commercial. Not affiliated with or endorsed by Nintendo.
See LICENSE and THIRD_PARTY_LICENSES.md.
''' % (versao, ambiente.ROM_SHA256, ambiente.BIOS_SHA256, EXE, HACK)


def leia_me_pt(versao):
    return '''SUPER MARIO ADVANCE - PORT NATIVO PARA PC %s

ESTE PACOTE NAO TEM O JOGO DENTRO. Voce precisa de dois arquivos seus:
  1. Uma copia limpa do Super Mario Advance (USA, Europe), .gba, 4.194.304 bytes
     SHA-256 %s
  2. A BIOS original do Game Boy Advance, gba_bios.bin, 16.384 bytes
     SHA-256 %s

COMO JOGAR (sem internet e sem instalar nada)
  1. Extraia a pasta inteira em um lugar onde voce possa gravar.
  2. Abra "%s" e escolha a ROM e a BIOS.
  3. Opcional: escolha um arquivo de mod. E recomendado o uso deste hack:
     %s
  4. Aperte PREPARAR. O launcher compila o jogo no seu PC, uma vez so: cerca de
     5 minutos em um PC rapido, de 10 a 30 minutos em um PC simples.
  5. Aperte JOGAR.
  Os seus arquivos nunca sao alterados. A ROM original e a ROM com o mod sao
  preparadas separadas, uma vez cada, e da para trocar quando quiser.
  Se algo der errado, o motivo fica em local\\prepare-log.txt.

CORES DA TELA E DISCORD
  Cores da tela: cores puras (Raw) ou a aparencia de cada tela do GBA, no
  launcher ou no menu do ESC. Com o Discord aberto, o seu perfil mostra a fase
  e os pontos; "Mostrar no Discord", no launcher, desliga isso.

MULTIPLAYER (2 a 4 jogadores, cada um no seu PC)
  Todos precisam desta mesma versao e do mesmo modo (todos com a ROM original,
  ou todos com o mod). A conexao e criptografada, mas os jogadores veem o IP
  uns dos outros: jogue com quem voce confia e escolha uma senha para a sala em
  redes compartilhadas.

Gratuito e sem fins lucrativos. Sem afiliacao nem apoio da Nintendo.
Veja LICENSE e THIRD_PARTY_LICENSES.md.
''' % (versao, ambiente.ROM_SHA256, ambiente.BIOS_SHA256, EXE, HACK)


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument('--build', type=Path, default=ambiente.BUILD); a.add_argument('--out', type=Path, default=RAIZ / 'dist'); a.add_argument('--no-audit', action='store_true')
    a = a.parse_args(); bld = a.build.resolve(); feito = bld / (ALVO + '.exe')
    if not feito.is_file(): sys.exit('build first: python tools/build.py')
    versao = re.search(r'project\(\w+ VERSION ([\d.]+)', (RAIZ / 'CMakeLists.txt').read_text('utf-8')).group(1)
    if 'GBARECOMP_GAME_MODULE:BOOL=ON' not in (bld / 'CMakeCache.txt').read_text('utf-8', 'replace'): sys.exit('this build has the game inside it, or no engine: python tools/build.py')
    nome = 'SuperMarioAdvance-PC-%s-windows-x64' % versao
    out = a.out.resolve(); pac = out / nome
    if pac.exists(): shutil.rmtree(pac)
    pac.mkdir(parents=True); shutil.copyfile(feito, pac / EXE)
    shutil.copyfile(bld / 'engine.dll', pac / 'engine.dll')
    print('DLLs:', ', '.join(compilador.dlls([pac / EXE, pac / 'engine.dll'], pac, ambiente.compilador(), SISTEMA)))
    compilador.monta(bld, pac / 'compiler')
    shutil.copytree(bld / 'assets', pac / 'assets'); shutil.copytree(RAIZ / 'launcher', pac / 'assets', dirs_exist_ok=True)
    if not re.search(r'(?m)^\d{15,22}\s*$', (pac / 'assets/discord_app_id.txt').read_text('utf-8')): print('warning: launcher/discord_app_id.txt has no application ID: the Discord status stays off')
    (pac / 'saves').mkdir(); (pac / 'saves/README.txt').write_text('Your saves are created here. / Os seus saves ficam aqui.\r\n')
    (pac / 'game.toml').write_bytes((RAIZ / 'game.toml').read_bytes())
    for f in ('LICENSE', 'THIRD_PARTY_LICENSES.md'): shutil.copyfile(RAIZ / f, pac / f)
    shutil.copytree(RAIZ / 'licenses', pac / 'licenses')
    for f, t in (('README.txt', leia_me(versao)), ('LEIA-ME.txt', leia_me_pt(versao))): (pac / f).write_bytes(t.replace('\n', '\r\n').encode('ascii'))
    raiz = os.environ.get('SystemRoot', 'C:/Windows')
    r = subprocess.run([str(pac / EXE), '--version'], cwd=pac, capture_output=True, text=True, errors='replace', timeout=60, env=dict({k: v for k, v in os.environ.items() if k.upper() != 'PATH'}, PATH=raiz + '\\System32;' + raiz))
    if r.returncode or versao not in r.stdout: sys.exit('the packaged program does not open without the compiler (%X): %s' % (r.returncode & 0xFFFFFFFF, r.stdout + r.stderr))
    if not a.no_audit and subprocess.run([sys.executable, '-B', str(ambiente.AQUI / 'audit.py'), str(pac)]).returncode: sys.exit('audit failed: nothing was zipped')
    z = out / (nome + '.zip'); z.unlink(missing_ok=True)
    with zipfile.ZipFile(z, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as f:
        for p in sorted(pac.rglob('*')):
            if p.is_file(): f.write(p, (Path(nome) / p.relative_to(pac)).as_posix())
    soma = lambda p: hashlib.sha256(p.read_bytes()).hexdigest()
    linhas = ['%s  %s' % (soma(z), z.name)] + ['%s  %s' % (soma(p), p.relative_to(out).as_posix()) for p in sorted(pac.rglob('*')) if p.is_file()]
    (out / 'SHA256SUMS.txt').write_bytes(('\n'.join(linhas) + '\n').encode('utf-8'))
    print('package:', z, '%.1f MB' % (z.stat().st_size / 1e6)); print('hashes: ', out / 'SHA256SUMS.txt')


if __name__ == '__main__': main()
