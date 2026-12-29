"""Gera src/traducao_dados.h: pausa e menus em portugues do Brasil.

Le as duas ROMs so para consulta: a limpa do jogador e a mesma com o hack SNES (ferramentas/build.py
monta as duas em build/). Os desenhos que o hack mudou sao poucos, mas cada ROM leva a sua tabela.
Cada trecho leva o CRC dos bytes originais; o jogo so troca o que bater.
Uso: py ferramentas/traducao/gera.py
"""
import math, os, struct, subprocess, sys, zlib
from pathlib import Path

RAIZ = Path(__file__).resolve().parents[2]
QUAL = os.environ.get('GERA_QUAL', 'mod')               # mod ou pura
sys.path.insert(0, str(RAIZ / Path(__file__).resolve().parents[1].name))
import ambiente
ROM = ambiente.rom().read_bytes() if QUAL == 'pura' else ambiente.rom_com_mod().read_bytes()
HEX = '.123456789ABCDEF'
MENU, OBJ, PAUSA, TITULO, PERS = 0x31C084, 0x315084, 0x2FE424, 0x336ED0, 0x329510
# onde o jogo deixa cada folha de desenhos na memoria de video
VRAM = {MENU: 0x06000000, OBJ: 0x06010000, PAUSA: 0x06016000, TITULO: 0x06013000, PERS: 0x06012000}
grupos = {}


def tile(base, k):
    b = ROM[base + k * 32:base + k * 32 + 32]
    return [[(b[y * 4 + (x >> 1)] >> ((x & 1) * 4)) & 15 for x in range(8)] for y in range(8)]


def tela(base, linhas):
    """Junta tiles (lista de linhas de indices) numa matriz de pixels."""
    m = []
    for l in linhas:
        t = [tile(base, k) for k in l]
        m += [[p for q in t for p in q[y]] for y in range(8)]
    return m


def texto(m):
    return '\n'.join(''.join(HEX[p] for p in l) for l in m)


def dados(grupo, em, novo, vram=0):
    velho = ROM[em:em + len(novo)]
    if velho != novo:
        grupos.setdefault(grupo, []).append((em, vram, zlib.crc32(velho), bytes(novo)))


def grava(grupo, base, linhas, m):
    for i, l in enumerate(linhas):
        for j, k in enumerate(l):
            b = bytearray()
            for y in range(8):
                p = m[i * 8 + y][j * 8:j * 8 + 8]
                b += bytes(p[x] | p[x + 1] << 4 for x in range(0, 8, 2))
            dados(grupo, base + k * 32, b, VRAM[base] + k * 32)


def meias(grupo, em, valores, ram=0):
    dados(grupo, em, struct.pack('<%dH' % len(valores), *valores), ram)


def le16(em, n):
    return list(struct.unpack_from('<%dH' % n, ROM, em))


def R(a, n):
    return list(range(a, a + n))


def poe(m, g, x, y, cor=None):
    for j, l in enumerate(g):
        for i, c in enumerate(l):
            if c not in '. ' and 0 <= y + j < len(m) and 0 <= x + i < len(m[0]):
                m[y + j][x + i] = HEX.index(c) if cor is None else cor


def contorno(m, tinta, cor, viz=None):
    viz = viz or [(a, b) for a in (-1, 0, 1) for b in (-1, 0, 1) if a or b]
    o = [l[:] for l in m]
    for y, l in enumerate(m):
        for x, p in enumerate(l):
            if p not in tinta and any(0 <= y + b < len(m) and 0 <= x + a < len(l) and
                                      m[y + b][x + a] in tinta for a, b in viz):
                o[y][x] = cor
    return o


# ------------------------------------------------- letreiros: letras de traco grosso
def traco(largura, altura, partes):
    """partes: (espessura, [pontos]); devolve o conjunto de pixels cobertos."""
    s = set()
    for esp, pts in partes:
        for (x0, y0), (x1, y1) in zip(pts, pts[1:]):
            d2 = (x1 - x0) ** 2 + (y1 - y0) ** 2
            for y in range(altura):
                for x in range(largura):
                    u, v = x + .5, y + .5
                    t = 0 if not d2 else max(0, min(1, ((u - x0) * (x1 - x0) + (v - y0) * (y1 - y0)) / d2))
                    if math.hypot(u - x0 - t * (x1 - x0), v - y0 - t * (y1 - y0)) <= esp / 2:
                        s.add((x, y))
    return s


def arco(cx, cy, rx, ry, a, b, n=24):
    return [(cx + rx * math.cos(math.radians(a + (b - a) * i / n)),
             cy + ry * math.sin(math.radians(a + (b - a) * i / n))) for i in range(n + 1)]


def recorta(m, tinta, x0, x1):
    """Letra original do letreiro: pixels de tinta entre as colunas."""
    s = {(x, y) for y, l in enumerate(m) for x, p in enumerate(l) if x0 <= x <= x1 and p in tinta}
    e = min(x for x, _ in s)
    return {(x - e, y) for x, y in s}


def linha(letras, frase, folga, espaco):
    s, x = [], 0
    for c in frase:
        if c == ' ':
            x += espaco
            continue
        g = letras[c]
        s.append({(a + x, b) for a, b in g})
        x += max(a for a, _ in g) + 1 + folga
    return s, x - folga


def pinta(m, letras, x0, cores, sombras):
    luz, meio, baixo, sombra = cores
    todos = {(x + x0, y) for g in letras for x, y in g}
    for x, y in todos:
        for a, b in sombras:
            if (x + a, y + b) not in todos:
                m[y + b][x + a] = sombra
    for g in letras:
        g = {(x + x0, y) for x, y in g}
        for x, y in g:
            c = meio
            if (x, y + 1) not in g or (x + 1, y) not in g and (x, y + 2) not in g:
                c = baixo
            if (x - 1, y) not in g or (x, y - 1) not in g:
                c = luz if (x, y + 1) in g else c
            m[y][x] = c


# "Choose a Game" -> "Escolha o Jogo"
L_JOGO = [R(r * 16, 16) + R(0x40 + r * 16, 13) for r in range(4)]
m = tela(MENU, L_JOGO)
o = lambda a, b: recorta(m, (3, 5, 7), a, b)
W, H = 24, 32
letras = {'s': o(83, 98), 'o': o(45, 62), 'h': o(27, 43), 'a': o(121, 139),
          'l': {(x, y) for x, y in o(27, 43) if x < 7},
          'E': traco(W, H, [(7.2, [(3.7, 8.7), (3.7, 25.2)]), (5.8, [(3, 8), (12, 8)]),
                            (5.4, [(3, 16.9), (11, 16.9)]), (5.8, [(3, 26), (12.2, 26)])]),
          'c': traco(W, H, [(6.6, arco(8.6, 19.5, 5.3, 6.1, 318, 42))]),
          'J': traco(W, H, [(7, [(11.4, 8.6), (11.4, 20)]), (6.4, arco(7.6, 20, 4, 5.6, 0, 165))]),
          'g': traco(W, H, [(5.4, arco(7.4, 16.3, 4.6, 3.9, 0, 360)), (5.6, [(13, 13), (13, 22)]),
                            (4.6, arco(8.2, 21.6, 5.2, 4.9, 0, 140))])}
fundo = [[(l[5] if 5 <= x <= 226 else l[x]) for x in range(232)] for l in m]
for y in range(3, 31):
    for x in range(232):
        fundo[y][x] = m[y][x] if x < 7 and m[y][x] in (0, 5, 8, 15) else m[y][x] if x > 224 and m[y][x] in (0, 5, 8, 15) else 15
s, larg = linha(letras, 'Escolha o Jogo', 1, 7)
print('Escolha o Jogo', larg)
pinta(fundo, s, 8 + (218 - larg) // 2, (7, 5, 3, 10), [(1, 0), (2, 0), (0, 1), (1, 1), (2, 1)])
grava('letreiro do jogo', MENU, L_JOGO, fundo)

# "Select a File" -> "Escolha o Arquivo" (o letreiro passa de 16 para 24 tiles)
L_ARQ = [R(0x100 + r * 16, 16) for r in range(4)]
m = tela(MENU, L_ARQ)
o = lambda a, b: recorta(m, (1, 6, 14), a, b)
W = 20
letras = {'c': traco(W, H, [(5, arco(6, 17, 3.4, 6.2, 315, 45))]), 'l': o(28, 32), 'a': o(71, 85), 'i': o(102, 106),
          'E': traco(W, H, [(5, [(2.6, 4.6), (2.6, 23.3)]), (4.6, [(2.4, 4.4), (8.7, 4.4)]),
                            (4.4, [(2.4, 13.6), (8, 13.6)]), (4.6, [(2.4, 23.6), (8.7, 23.6)])]),
          's': traco(W, H, [(4.5, [(8.4, 12.2), (7.2, 10.7), (5.5, 10.3), (3.4, 11), (2.6, 12.6), (3.2, 14.4),
                                   (5.5, 16.4), (7.8, 18.6), (8.4, 20.6), (7.4, 22.9), (5.5, 23.6),
                                   (3.6, 23.1), (2.5, 21.6)])]),
          'o': traco(W, H, [(5, arco(6, 17, 3.5, 6.4, 0, 360))]),
          'h': traco(W, H, [(5, [(2.6, 4.6), (2.6, 23.4)]), (4.8, arco(5.9, 13.8, 3.3, 3.3, 180, 360)),
                            (5, [(9.2, 13.6), (9.2, 23.4)])]),
          'A': traco(W, H, [(5, [(6.6, 4.6), (2.7, 23.4)]), (5, [(6.6, 4.6), (10.5, 23.4)]), (4, [(4, 18), (9, 18)])]),
          'r': traco(W, H, [(5, [(2.6, 10.6), (2.6, 23.4)]), (4.6, [(2.8, 13.4), (4.6, 11), (7, 10.4)])]),
          'q': traco(W, H, [(4.6, arco(5.7, 14.8, 3.4, 4.6, 0, 360)), (4.8, [(9.3, 10.6), (9.3, 23.4)])]),
          'u': traco(W, H, [(5, [(2.6, 10.6), (2.6, 19.6)]), (4.8, arco(5.9, 20, 3.3, 3.4, 180, 0)),
                            (5, [(9.2, 10.6), (9.2, 23.4)])]),
          'v': traco(W, H, [(5, [(2.6, 10.6), (5.9, 23)]), (5, [(9.2, 10.6), (5.9, 23)])])}
limpo = []
for y, l in enumerate(m):
    n = [8 if p == 9 else p for p in l]
    if 2 <= y < 28:
        n = [p if x < 1 or x > 126 or (y == 2 and p in (7, 8)) else 10 for x, p in enumerate(n)]
    limpo.append(n[:64] + [n[62]] * 64 + n[64:])
s, larg = linha(letras, 'Escolha o Arquivo', 1, 4)
print('Escolha o Arquivo', larg)
pinta(limpo, s, (192 - larg) // 2 - 1, (1, 14, 6, 9), [(1, 0), (2, 0), (0, 1), (1, 1), (2, 1), (1, 2), (2, 2)])
livres = R(0x1C0, 32)
assert not any(ROM[MENU + 0x1C0 * 32:MENU + 0x1E0 * 32])
novas = [L_ARQ[r] + livres[r * 8:r * 8 + 8] for r in range(4)]
grava('letreiro do arquivo', MENU, novas, limpo)
mapa = []
for r in range(4):
    mapa += [0xA0] * 3 + [0x4000 | k for k in novas[r]] + [0xA0] * 5
antigo = le16(0x320384, 128)
assert antigo[7] == 0x4100 and antigo[22] == 0x410F
meias('letreiro do arquivo', 0x320384, mapa, 0x0600D000)

# ------------------------------------------------- painel dos arquivos
def monta(gl, frase, folga):
    alt = max(len(gl[c]) for c in frase)
    l = [''] * alt
    for n, c in enumerate(frase):
        g = gl[c]
        w = len(g[0])
        for y in range(alt):
            l[y] += ('.' * folga if n else '') + (g[y] if y < len(g) else '.' * w)
    return l


L = [[0x140, 0x141], [0x150, 0x151]]
m = tela(MENU, L)
for y in range(5, 14):
    m[y] = [7] * 16
MINI = {'A': ['.1.', '1.1', '1.1', '111', '1.1', '1.1'], 'R': ['11.', '1.1', '1.1', '11.', '1.1', '1.1'],
        'Q': ['.11.', '1..1', '1..1', '1..1', '1.1.', '.1.1']}
poe(m, monta(MINI, 'ARQ', 1), 2, 7)
m = contorno(m, (1,), 14)
for y in (11,):
    m[y][14] = m[y][15] = 14
grava('painel dos arquivos', MENU, L, m)

L = [R(0x145, 3), R(0x155, 3)]
m = tela(MENU, L)
for y in range(3, 11):
    m[y] = [10] * 24
m[11] = [7] + [2] * 23
F5 = {'M': ['1...1', '11.11', '1.1.1', '1...1', '1...1'], 'U': ['1.1', '1.1', '1.1', '1.1', '111'],
      'N': ['1..1', '11.1', '1111', '1.11', '1..1'], 'D': ['11.', '1.1', '1.1', '1.1', '11.'],
      'O': ['111', '1.1', '1.1', '1.1', '111']}
poe(m, monta(F5, 'MUNDO', 1), 1, 4)
c = [l[:] for l in m]
for x in range(24):
    if m[8][x] == 1:
        c[9][x] = 8
grava('painel dos arquivos', MENU, L, c)

L = [R(0x180, 3), R(0x190, 3)]
m = tela(MENU, L)
for y in range(4, 10):
    for x in range(3, 21):
        if m[y][x] in (1, 10) and not (x < 4 and m[y][x] == 10) and x < 20:
            m[y][x] = 6
F6 = {'N': ['1..1', '11.1', '11.1', '1.11', '1.11', '1..1'], 'O': ['111', '1.1', '1.1', '1.1', '1.1', '111'],
      'V': ['1.1', '1.1', '1.1', '1.1', '1.1', '.1.']}
n = [[0] * 24 for _ in range(16)]
poe(n, monta(F6, 'NOVO', 1), 4, 4)
for y in range(16):
    for x in range(24):
        if n[y][x]:
            m[y][x] = 1
            for a, b in ((1, 0), (0, 1), (1, 1)):
                if not n[y + b][x + a] and m[y + b][x + a] in (6, 12):
                    m[y + b][x + a] = 10
grava('painel dos arquivos', MENU, L, m)

B = {'A': ['..55..', '.5555.', '.5555.', '55..55', '55..55', '555555', '555555', '55..55', '55..55', '55..55'],
     'P': ['55555.', '555555', '55..55', '55..55', '555555', '55555.', '55....', '55....', '55....', '55....'],
     'G': ['.5555.', '555555', '55..55', '55....', '55.555', '55.555', '55..55', '55..55', '555555', '.5555.'],
     'R': ['55555.', '555555', '55..55', '55..55', '55555.', '55555.', '55..55', '55..55', '55..55', '55..55'],
     'C': ['.555.', '55555', '55.55', '55...', '55...', '55...', '55...', '55.55', '55555', '.555.'],
     'N': ['55..55', '555.55', '555.55', '555555', '555555', '55.555', '55.555', '55..55', '55..55', '55..55'],
     'E': ['55555', '55555', '55...', '55...', '5555.', '5555.', '55...', '55...', '55555', '55555'],
     'L': ['55...', '55...', '55...', '55...', '55...', '55...', '55...', '55...', '55555', '55555']}
for frase, k, folga in (('APAGAR', 0x160, 2), ('CANCELAR', 0x167, 1)):
    L = [R(k, 7), R(k + 16, 7)]
    m = tela(MENU, L)
    for y in range(15):
        m[y] = [7] * 56
    g = monta(B, frase, folga)
    poe(m, g, (56 - len(g[0])) // 2, 3)
    grava('painel dos arquivos', MENU, L, contorno(m, (5,), 4))

# ------------------------------------------------- caixa APAGAR? NAO SIM
V = {'P': ['111111..', '11..111.', '11..111.', '111111..', '11......', '11......', '11......', '........'],
     'G': ['.11111..', '11..111.', '11......', '11.1111.', '11..111.', '11..111.', '.11111..', '........'],
     'I': ['.111111.', '...11...', '...11...', '...11...', '...11...', '...11...', '.111111.', '........'],
     'M': ['11...11.', '111.111.', '1111111.', '1111111.', '11.1.11.', '11...11.', '11...11.', '........'],
     '~': ['..111.1.', '.1.111..', '..111...', '.11.111.', '1111111.', '11..111.', '11..111.', '........']}
onde = {'A': 0x187, 'R': 0x188, '?': 0x189, 'N': 0x18A, 'O': 0x18B, 'S': 0x18E, '>': 0x18F,
        'P': 0x18C, 'G': 0x18D, 'I': 0x1E7, 'M': 0x1E8, '~': 0x1E9, ' ': 0x19F}
assert not any(ROM[MENU + 0x1E7 * 32:MENU + 0x1EA * 32])
for c, g in V.items():
    m = [[6] * 8 for _ in range(8)]
    poe(m, g, 0, 0)
    grava('caixa de apagar', MENU, [[onde[c]]], m)
for em, velho, novo in ((0x3207CA, [0x19F, 0x18D, 0x188, 0x187, 0x18E, 0x18D, 0x189, 0x19F], ' APAGAR?'),
                        (0x32080A, [0x19F, 0x19F, 0x18F, 0x18A, 0x18B, 0x19F, 0x19F, 0x19F], '  >N~O  '),
                        (0x32084A, [0x19F, 0x19F, 0x19F, 0x18C, 0x18D, 0x18E, 0x19F, 0x19F], '   SIM  ')):
    assert le16(em, 8) == velho
    # a seta anda entre as linhas: fica de fora da troca
    novo = [onde[c] for c in novo]
    k = 0 if em == 0x3207CA else 3
    assert novo[:k] == velho[:k]
    meias('caixa de apagar', em + k * 2, novo[k:], 0x0600E3C6 + em - 0x3207CA + k * 2)

# ------------------------------------------------- TOP-SCORE -> RECORDE
F = {'R': ['11111.', '11..11', '11111.', '11.11.', '11..11'], 'E': ['111111', '11....', '11111.', '11....', '111111'],
     'C': ['.11111', '11....', '11....', '11....', '.11111'], 'O': ['.1111.', '11..11', '11..11', '11..11', '.1111.'],
     'D': ['11111.', '11..11', '11..11', '11..11', '11111.']}
m = [[3] * 72 for _ in range(8)]
poe(m, monta(F, 'RECORDE', 2), 1, 1)
grava('recorde', OBJ, [R(0x1EA, 9)], contorno(m, (1,), 2))

# ------------------------------------------------- pausa
velhas = dict(zip('SAVEQUITRY', R(8, 10)))
velhas.update(zip('COND', R(0x28, 4)))
velhas['G'] = 0x2C
g = {c: tile(PAUSA, k) for c, k in velhas.items()}
g['L'] = [[7] * 8] + [[14] * 3 + [7] * 5 for _ in range(6)] + [[14] * 7 + [7]]
lugar = dict(zip(R(8, 10) + R(0x28, 6), 'CONTINUARDSALVEG'))
for k, c in lugar.items():
    grava('pausa', PAUSA, [[k]], g[c])
for k in (0, 0x20):      # PAUSE -> PAUSA
    grava('pausa', PAUSA, [[7 + k]], tile(PAUSA, 4 + k))
CONT, INUA, SALV, EG, AR, NT, SA = 8, 12, 0x28, 0x2C, 15, 10, 0x28
U1 = {'C': 8, 'O': 9, 'N': 10, 'T': 11, 'I': 12, 'U': 14, 'A': 15, 'R': 16, 'D': 17, 'S': 0x28, 'L': 0x2A, 'V': 0x2B,
      'E': 0x2C, 'G': 0x2D}
LINHAS = (['CONT', 'INUA', 'R'], ['SALV', 'AR', ' ', 'E', ' ', 'S', 'EG', 'U', 'I', 'R'],
          ['SALV', 'AR', ' ', 'E', ' ', 'SA', 'I', 'R'],
          ['T', 'E', 'NT', 'AR', ' ', 'D', 'E', ' ', 'N', 'O', 'V', 'O'])
def sprites(y0, n, total):
    s = []
    for i, l in enumerate(LINHAS[:n]):
        x, y = 0x38, y0 + 16 * i
        for p in l:
            if p != ' ':
                k = U1[p[0]]
                assert ''.join(lugar[k + j] for j in range(len(p))) == p, p
                s.append([y | (0x4000 if len(p) > 1 else 0), x | (0x4000 if len(p) == 4 else 0), 0x2300 | k, 0])
            x += 8 * len(p)
    assert len(s) <= total, (len(s), total)
    s += [s[-1]] * (total - len(s))
    return [v for e in s for v in e]
assert le16(0x34848C, 3) == [0x4048, 0x38, 0x2328] and le16(0x347380, 3) == [0x4040, 0x38, 0x2328]
meias('pausa', 0x34848C, sprites(0x48, 4, 27), 0x03005750)
meias('pausa', 0x347380, sprites(0x40, 3, 21), 0x03005708)

# ------------------------------------------------- titulo
T = {'U': ['##..##'] * 7 + ['.####.'], 'J': ['....##'] * 5 + ['##..##'] * 2 + ['.####.'], 'l': ['##'] * 8,
     'M': ['##...##', '###.###', '#######', '#######', '##.#.##', '##.#.##', '##...##', '##...##'],
     'i': ['##', '##', '..'] + ['##'] * 5, 't': ['....', '##..', '##..', '####', '##..', '##..', '##..', '.###'],
     'j': ['.##', '.##', '...'] + ['.##'] * 6 + ['##.'],
     'm': ['........'] * 3 + ['#######.'] + ['##.##.##'] * 4, 'u': ['......'] * 3 + ['##..##'] * 4 + ['.###.#'],
     'o': ['......'] * 3 + ['.####.', '##..##', '##..##', '##..##', '.####.'],
     'a': ['......'] * 3 + ['.###..', '##.##.', '##.##.', '##.##.', '.####.'],
     'd': ['....##'] * 3 + ['.#####', '##..##', '##..##', '##..##', '.#####'],
     'g': ['......'] * 3 + ['.#####', '##..##', '##..##', '##..##', '.#####', '....##', '.####.'],
     'r': ['.....'] * 3 + ['##.##', '#####', '##...', '##...', '##...'], ' ': ['...'] * 8}
T['a'] = ['......'] * 3 + ['.###..', '##.##.', '##.##.', '##.##.', '.##.##']
def rotulo(frase, larg):
    g = monta(T, frase, 1)
    m = [[0] * larg for _ in range(24)]
    assert len(g[0]) + 2 <= larg, (frase, len(g[0]))
    for y, l in enumerate(g):
        for x, c in enumerate(l):
            if c == '#':
                topo = (y == 0 or g[y - 1][x] != '#') and (x == 0 or l[x - 1] != '#')
                m[y + 6][x + 1] = 13 if topo else 14
    # contorno e mais uma linha de sombra embaixo, como no original
    v = [(a, b) for a in (-1, 0, 1) for b in (-1, 0, 1)] + [(a, -2) for a in (-1, 0, 1)]
    return contorno(m, (13, 14), 15, v)
def pedaco(m, x, y, w, h):
    return [l[x:x + w] for l in m[y:y + h]]
m = rotulo('Um Jogador', 80)
grava('titulo', TITULO, [R(0, 10), R(0x20, 10)], pedaco(m, 0, 0, 80, 16))
assert not any(p for l in m[16:] for x, p in enumerate(l) if not 32 <= x < 48)
grava('titulo', TITULO, [[0xA, 0xB]], pedaco(m, 32, 16, 16, 8))
grava('titulo', TITULO, [[0x2A, 0x2B]], [[0] * 16 for _ in range(8)])
m = rotulo('Multijogador', 72)
assert not any(p for l in m[:8] for p in l[64:])
assert not any(p for l in m[16:] for x, p in enumerate(l) if not (24 <= x < 32 or 36 <= x < 52))
grava('titulo', TITULO, [R(0xC, 8), R(0x2C, 8)], pedaco(m, 0, 0, 64, 16))
grava('titulo', TITULO, [[0x34]], pedaco(m, 64, 8, 8, 8))
grava('titulo', TITULO, [[0x35]], pedaco(m, 24, 16, 8, 8))
grava('titulo', TITULO, [[0x15, 0x16]], pedaco(m, 36, 16, 16, 8))
achou = [0, 0]
for em in range(0x33F282, 0x33F430, 2):
    x, y, k, _ = le16(em, 4)
    if (x, k) == (0x10, 0x18A) and y == 0x10:
        meias('titulo', em, [0x20]); achou[0] += 1
    if (x, k) == (0x28, 0x195) and y in (0x10, 0x20):
        meias('titulo', em, [0x24]); achou[1] += 1
print('tabelas do titulo ajustadas', achou)
assert achou == [4, 4]

# ------------------------------------------------- escolha do personagem
def pequeno(frase, k, larg=24):
    P = {'F': ['111', '1..', '11.', '1..', '1..', '1..'], 'O': ['.11.', '1..1', '1..1', '1..1', '1..1', '.11.'],
         'R': ['111.', '1..1', '1..1', '111.', '1.1.', '1..1'], 'A': ['.11.', '1..1', '1..1', '1111', '1..1', '1..1'],
         '&': ['.11.', '1..1', '1...', '1..1', '.11.', '..1.', '.11.'], 'P': ['111.', '1..1', '1..1', '111.', '1...', '1...'],
         'V': ['1..1', '1..1', '1..1', '1..1', '.11.', '.11.'], 'E': ['111', '1..', '11.', '1..', '1..', '111'],
         'L': ['1..', '1..', '1..', '1..', '1..', '111'], 'C': ['.11.', '1..1', '1...', '1...', '1..1', '.11.'],
         'U': ['1..1', '1..1', '1..1', '1..1', '1..1', '.11.'], '.': ['.', '.', '.', '.', '.', '1']}
    g = monta(P, frase, 1)
    assert len(g[0]) <= larg, frase
    m = [[0] * larg for _ in range(8)]
    poe(m, g, 0, 1)
    grava('escolha do personagem', PERS, [R(k, 3)], contorno(m, (1,), 9, [(0, -1)]))
pequeno('FOR&A', 0)
pequeno('VELOC', 3)
pequeno('PULO', 0x20)
q = [l[:] for l in tile(PERS, 0x1E)]
q[4][4:7] = [14, 13, 13]
q[5][3:7] = [3, 13, 13, 13]
q[6] = [3, 14, 14, 13, 13, 13, 13, 3]
q[7] = [0, 3, 3, 3, 3, 3, 3, 3]
assert not any(ROM[PERS + 0x3D * 32:PERS + 0x3E * 32])
grava('escolha do personagem', PERS, [[0x3D]], q)
cod = dict(zip('ABCDEFGHIJKLMNOP', R(0x110, 16)))
cod.update(zip('RSTUVWXYZ-?', R(0x126, 11)))
cod['Q'] = 0x13D
t = le16(0x340D6C, 52)
assert t[2] == 0x112 and t[48] == 0x70
n = [v for i, c in enumerate('QUEM VAI JOGAR?') if c != ' ' for v in (i * 8, 0, cod[c], 0)]
assert len(n) == 52
meias('escolha do personagem', 0x340D6C, n)

# ------------------------------------------------- saida
FOLHAS = (0xE353C, 0xEEB98)                      # desenhos que a ROM guarda comprimidos (Huffman)


def diferenca(novos, minimo=8):
    """Descreve `novos` como copias da ROM do jogador mais o que e so da traducao.

    O codigo-fonte e o executavel nao levam nenhum trecho da ROM: so a posicao de onde copiar.
    Devolve ([(origem ou None, tamanho)], bytes proprios). A origem conta a ROM e depois as folhas abertas.
    """
    from huffman import abre
    fonte = ROM + b''.join(abre(ROM, o)[0] for o in FOLHAS)
    quero = {novos[i:i + minimo] for i in range(len(novos) - minimo + 1)}
    onde = {}
    for i in range(len(fonte) - minimo + 1):
        p = fonte[i:i + minimo]
        if p in quero:
            l = onde.setdefault(p, [])
            if len(l) < 64:
                l.append(i)
    partes, proprios, i = [], bytearray(), 0
    while i < len(novos):
        melhor = (0, 0)
        for o in onde.get(novos[i:i + minimo], ()):
            n = minimo
            while i + n < len(novos) and o + n < len(fonte) and n < 65535 and novos[i + n] == fonte[o + n]:
                n += 1
            melhor = max(melhor, (n, o))
        if melhor[0] >= minimo:
            partes.append((melhor[1], melhor[0]))
            i += melhor[0]
        else:
            if partes and partes[-1][0] is None:
                partes[-1] = (None, partes[-1][1] + 1)
            else:
                partes.append((None, 1))
            proprios.append(novos[i])
            i += 1
    return partes, bytes(proprios)


def saida():
    o = ['namespace %s {' % QUAL, 'inline const char* const kGrupos[] = {']
    o += ['    "%s",' % g for g in grupos] + ['};', '', 'inline constexpr Trecho kTrechos[] = {']
    todos = bytearray()
    for i, (g, l) in enumerate(grupos.items()):
        for em, vr, crc, novo in l:
            o.append('    {%d, 0x%06X, 0x%X, 0x%08Xu, %d, %d},' % (i, em, vr, crc, len(novo) if em else len(novo) // 2, len(todos)))
            todos += novo
    partes, proprios = diferenca(bytes(todos))
    o += ['};', '', '',
          'inline constexpr uint32_t kFolhas[] = {%s};         // desenhos comprimidos; abertos, vem depois da ROM' % ', '.join('0x%X' % f for f in FOLHAS),
          'inline constexpr uint32_t kRomTamanho = 0x%X, kNovosTamanho = %d, kNovosCrc = 0x%08Xu;' % (len(ROM), len(todos), zlib.crc32(bytes(todos))),
          'inline constexpr Pedaco kPedacos[] = {']
    linha = ['{%s,%d}' % ('kProprio' if a is None else '0x%X' % a, n) for a, n in partes]
    o += ['    ' + ','.join(linha[i:i + 10]) + ',' for i in range(0, len(linha), 10)]
    o += ['};', '', 'inline constexpr uint8_t kProprios[] = {']
    o += ['    ' + ','.join(str(b) for b in proprios[i:i + 32]) + ',' for i in range(0, len(proprios), 32)]
    o += ['};', '']
    print('desenhos: %d bytes, %d copias da ROM do jogador, %d bytes proprios' % (len(todos), sum(a is not None for a, _ in partes), len(proprios)))
    extra, frase = letreiro
    o += ['// FASE COMPLETA!: P e T em seis quadros de brilho, e a frase (tile de cima de cada letra)',
          'inline constexpr uint8_t kLetreiroTiles[6][128] = {']
    o += ['    {' + ','.join(str(b) for b in extra[i:i + 128]) + '},' for i in range(0, len(extra), 128)]
    o += ['};', 'inline constexpr uint16_t kLetreiroFrase[14] = {' + ', '.join('0x%04X' % v for v in frase) + '};', '}', '']
    Path(os.environ['GERA_SAIDA']).write_text('\n'.join(o), encoding='ascii', newline='\n')
    # nenhum byte pode ser trocado por dois trechos
    v = sorted((em, em + len(n)) for l in grupos.values() for em, _, _, n in l if em)
    assert all(a[1] <= b[0] for a, b in zip(v, v[1:]))
    print('trechos', len(v), 'bytes', len(todos), {g: len(l) for g, l in grupos.items()})


CABECA = """// Gerado por ferramentas/traducao/gera.py. Nao edite a mao.
#pragma once
#include <cstdint>

// ram: copia que o jogo mantem em memoria (0 = nenhuma)
// rom 0: so existe na memoria; os bytes originais vem logo depois dos novos
struct Trecho { uint32_t grupo, rom, ram, crc, tamanho, inicio; };
// Os desenhos novos, sem nenhum byte da ROM: de onde copiar na ROM do jogador e o que e so da traducao.
struct Pedaco { uint32_t origem, tamanho; };                  // origem kProprio: dos kProprios, em ordem
inline constexpr uint32_t kProprio = 0xFFFFFFFFu;

"""


def tudo():
    partes = []
    for qual in ('mod', 'pura'):
        f = RAIZ / ('src/traducao_%s.tmp' % qual)
        subprocess.run([sys.executable, '-B', __file__], check=True, env=dict(os.environ, GERA_QUAL=qual, GERA_SAIDA=str(f)))
        partes.append(f.read_text('ascii')); f.unlink()
    (RAIZ / 'src/traducao_dados.h').write_text(CABECA + '\n'.join(partes), encoding='ascii', newline='\n')


if __name__ == '__main__' and 'GERA_SAIDA' not in os.environ:
    tudo()
elif __name__ == '__main__':
    import fases, final, letreiros, multi
    fases.tudo(sys.modules['__main__'])
    final.tudo(sys.modules['__main__'])
    letreiros.tudo(sys.modules['__main__'])
    letreiros.perfeito(sys.modules['__main__'])
    multi.tudo(sys.modules['__main__'])
    saida()
    if len(sys.argv) > 1:                      # copia da ROM so para conferir os desenhos
        r = bytearray(ROM)
        for l in grupos.values():
            for em, _, _, n in l:
                if em:
                    r[em:em + len(n)] = n
        Path(sys.argv[1]).write_bytes(r)

