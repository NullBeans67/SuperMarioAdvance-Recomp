"""Bateria do multiplayer: Classic e Battle com som melhorado e traducao, 2 programas neste PC.

  py bateria.py preparar             liga os dois consoles e deixa os pontos classic1 e battle1 prontos
  py bateria.py normal [QUADROS]     uma partida longa de cada, uma por vez (mede o tempo por quadro)
  py bateria.py errar [N]            N partidas de cada com rollback forcado (3 por vez)
  py bateria.py idiomas              pt/en, en/pt e en/en, com fotos
Opcoes extras depois de -- vao para o prova.py.
"""
import re, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
A = Path(__file__).resolve().parent
PROVAS = Path(os.environ.get('PROVAS') or A.parent.parent / 'build-multiplayer/provas')
extra = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
arg = sys.argv[1:sys.argv.index('--')] if extra else sys.argv[1:]


def prova(*x):
    r = subprocess.run([sys.executable, str(A / 'prova.py'), 'roteiro', *map(str, x), *extra], capture_output=True, text=True, encoding='utf8', errors='replace')
    return r.stdout + r.stderr


def ticks(p):
    """Ultima versao de cada quadro: botoes e estado iguais nos dois lados?"""
    def ler(j):
        d = {}
        for l in open(PROVAS / p / ('j%d/ticks.txt' % j)):
            q = l.split()
            if len(q) == 5: d[int(q[0])] = q[1:]
        return d
    a, b = ler(1), ler(2); com = sorted(set(a) & set(b))
    return '%d quadros, %d com estado diferente' % (len(com), sum(a[t][3] != b[t][3] for t in com))


def resumo(nome, t):
    r = ['saidas ' + '/'.join(re.findall(r'saiu com (.+)', t)), (re.findall(r'SINCRONIA: .*', t) or ['SEM SINCRONIA'])[0]]
    r += ['refeitos ' + '/'.join(re.findall(r'replay=(\d+)', t))] + re.findall(r'\[NETTEST\] (quadros.*)', t) + re.findall(r'shadow: (.*)', t)
    r += [l for l in t.splitlines() if 'DEGRADED' in l][:4]
    print(nome + '\n    ' + '\n    '.join(r), flush=True)


modo = arg[0]
if modo == 'preparar':
    resumo('ligacao', prova('multi', '--quadros', 2160))
    with ThreadPoolExecutor(2) as ex:
        for m, t in zip(('classic1', 'battle1'), ex.map(lambda m: prova(m, '--de', 'multi', '--quadros', 900), ('classic1', 'battle1'))): resumo(m, t)
elif modo == 'normal':
    for m in ('classic', 'battle'): resumo(m, prova('jogo', '--de', m + '1', '--saida', m + '2', '--quadros', arg[1] if len(arg) > 1 else 3600, '--som'))
elif modo == 'errar':
    itens = [(m, i) for i in range(int(arg[1]) if len(arg) > 1 else 6) for m in ('battle', 'classic')]
    def uma(x):
        n = '%s_errar%d' % x
        return n, prova('jogo', '--de', x[0] + '1', '--saida', n, '--quadros', 1200, '--ritmo', '--errar', '--som')
    with ThreadPoolExecutor(3) as ex:
        for n, t in ex.map(uma, itens):
            log = ''.join((PROVAS / n / j / 'log.txt').read_text(errors='replace') for j in ('j1', 'j2'))
            resumo(n, t); print('    %s; perdidas=%d divergencias=%d' % (ticks(n), log.count('correction LOST'), log.count('BASELINE FORK')), flush=True)
elif modo == 'idiomas':
    def uma(i):
        n = 'idioma-' + i.replace(',', '-'); return n, prova('multi', '--saida', n, '--quadros', 2160, '--idiomas', i, '--fotos', 60)
    with ThreadPoolExecutor(3) as ex:
        for n, t in ex.map(uma, ('pt,en', 'en,pt', 'en,en')): resumo(n, t)
