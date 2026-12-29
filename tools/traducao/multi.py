"""Textos do multijogador (Passo 2). Chamado por gera.py.

CHECKING -> CHECANDO, PRESS START -> APERTE START, CLASSIC -> CLASSICO e BATTLE -> BATALHA
(menu, desenhado por src/traducao.cpp, e as duas placas amarelas do titulo).
Opcoes da batalha: LEVEL -> NIVEL, FIREBALL -> FOGO, HANDICAP -> VANTAGEM, EASY/HARD -> FACIL/DIFICIL e
NO/YES -> NAO/SIM (com acentos no jogo). Avisos do cabo: PLEASE WAIT -> ESPERE, ERROR -> ERRO e
TRANSMITTING DATA -> TRANSMITINDO DADOS.
"""
import struct
from huffman import abre, arvore, fecha

GRUPO = 'multijogador'
FOLHA = 0xEEB98                                  # desenhos do titulo do Mario Bros. (Huffman)
LETRAS = 0xEA998                                 # quadradinhos do fundo do menu

# (x, y, largura, altura, quadradinho) de cada sprite
CLASSICO = [(64, 16, 1, 2, 0x24E), (48, 0, 2, 1, 0x23E), (16, 0, 4, 1, 0x23A), (48, 24, 2, 1, 0x250), (32, 24, 2, 2, 0x24C),
            (0, 24, 4, 2, 0x248), (32, 8, 4, 2, 0x244), (0, 8, 4, 2, 0x240)]
BATALHA = [(64, 16, 2, 2, 0x212), (32, 16, 4, 2, 0x20E), (0, 16, 4, 2, 0x20A), (64, 0, 2, 2, 0x208), (32, 0, 4, 2, 0x204),
           (0, 0, 4, 2, 0x200)]

# letras de 8 x 15 da placa BATALHA
BLOCO = {'B': ['######..', '#######.', '#######.', '###.###.', '###.###.', '###.###.', '######..', '#######.', '###.####',
               '###..###', '###..###', '###.####', '########', '#######.', '######..'],
         'A': ['..####..', '..####..', '..####..', '..####..', '.##..##.', '.##..##.', '.##..##.', '.##..##.', '.######.',
               '########', '########', '###..###', '###..###', '###..###', '###..###'],
         'T': ['########', '########', '########', '########'] + ['..####..'] * 11,
         'L': ['###.....'] * 11 + ['######..'] * 4,
         'H': ['###..###'] * 6 + ['########'] * 4 + ['###..###'] * 5}


# letras de 6 x 8 das opcoes da batalha
GRANDE = {'N': '##..## ###.## ###.## ###### ##.### ##.### ##..## ##..##', 'I': '.####. ..##.. ..##.. ..##.. ..##.. ..##.. ..##.. .####.',
          'V': '##..## ##..## ##..## ##..## ##..## .####. .####. ..##..', 'E': '###### ###### ##.... #####. #####. ##.... ###### ######',
          'L': '##.... ##.... ##.... ##.... ##.... ##.... ###### ######', 'F': '###### ###### ##.... #####. #####. ##.... ##.... ##....',
          'O': '.####. ###### ##..## ##..## ##..## ##..## ###### .####.', 'G': '.####. ###### ##.... ##.### ##.### ##..## ###### .####.',
          'A': '.####. .####. ##..## ##..## ###### ###### ##..## ##..##', 'T': '###### ###### ..##.. ..##.. ..##.. ..##.. ..##.. ..##..',
          'M': '#....# ##..## ###### ###### ##..## ##..## ##..## ##..##'}
# respostas, 6 x 6; com acento a letra tem 5 linhas e o acento fica na de cima
BAIXA = {'F': '###### ##.... #####. ##.... ##.... ##....', 'C': '.##### ##.... ##.... ##.... ##.... .#####', 'I': '.####. ..##.. ..##.. ..##.. ..##.. .####.',
         'S': '.##### ##.... .####. ....## ....## #####.', 'D': '#####. ##..## ##..## ##..## ##..## #####.', 'L': '##.... ##.... ##.... ##.... ##.... ######',
         'i': '## ## ## ## ## ##', "i'": '.# .. ## ## ## ## ##', "A'": '...##. ...... .####. ##..## ###### ##..## ##..##',
         'A~': '.##.#. ...... .####. ##..## ###### ##..## ##..##'}


def pinta(largura, altura, pecas, cheio, borda, cantos):
    """Junta letras (x, y, linhas) numa matriz e contorna."""
    tinta = {(x + c, y + l) for x, y, d in pecas for l, linha in enumerate(d.split()) for c, v in enumerate(linha) if v == '#'}
    viz = [(a, b) for a in (-1, 0, 1) for b in (-1, 0, 1) if (a or b) and (cantos or not (a and b))]
    return [[cheio if (x, y) in tinta else borda if any((x + a, y + b) in tinta for a, b in viz) else 0
             for x in range(largura)] for y in range(altura)]


def junta(f, pecas, W, H):
    m = [[0] * W for _ in range(H)]
    for x, y, w, h, k in pecas:
        for l in range(h * 8):
            for c in range(w * 8):
                b = f[(k + (l >> 3) * 32 + (c >> 3)) * 32 + (l & 7) * 4 + ((c & 7) >> 1)]
                m[y + l][x + c] = (b >> ((c & 1) * 4)) & 15
    return m


def separa(f, pecas, m):
    for x, y, w, h, k in pecas:
        for l in range(h * 8):
            for c in range(0, w * 8, 2):
                f[(k + (l >> 3) * 32 + (c >> 3)) * 32 + (l & 7) * 4 + ((c & 7) >> 1)] = m[y + l][x + c] | m[y + l][x + c + 1] << 4


def riscos(x, y):
    """Brilho diagonal da placa, para tapar o lugar das letras antigas."""
    return {0: 1, 1: 9, 9: 9}.get((x + y * 3 // 4) % 23, 10)


def placa_batalha(m):
    for y in range(8, 24):
        for x in range(9, 71):
            if m[y][x] in (3, 4, 5, 6, 7, 8) or (y, x) == (8, 9):
                m[y][x] = riscos(x, y)
    tinta = set()
    for n, c in enumerate('BATALHA'):
        for y, l in enumerate(BLOCO[c]):
            tinta |= {((9, 18, 27, 36, 45, 53, 62)[n] + x, 8 + y) for x, v in enumerate(l) if v == '#'}
    for x, y in tinta:
        for a, b in ((1, 0), (0, 1), (1, 1)):
            if (x + a, y + b) not in tinta:
                m[y + b][x + a] = 3
    for x, y in tinta:
        borda = (x - 1, y) not in tinta or (x, y - 1) not in tinta
        m[y][x] = 5 if borda else 7 if (x + y) % 11 in (0, 1) else 6


def placa_classico(G, m):
    # fica o "Cla" original; "ssico" e o acento sao novos
    escuro = (3, 4, 5)
    for y in range(8, 30):
        for x in range(35, 60):
            parafuso = x > 56 and y > 20
            if m[y][x] in escuro and not parafuso and not (x == 35 and y > 21):
                m[y][x] = riscos(x, y)
    b = lambda x: 23.6 - (x - 35) * .2              # linha de base inclinada
    P = lambda *p: [(x, b(x) - h) for x, h in p]
    s = lambda x: P((x, .3), (x + 2.4, 3.4), (x + 3.3, 6.6), (x + 3.9, 4.2), (x + 4.7, 2.2), (x + 4.2, .3), (x + 2.6, .2))
    tracos = [(1.2, P((33.5, .6), (35.4, .8))), (1.25, s(35)), (1.25, s(40.2)), (1.2, P((44.6, .4), (46, 2), (47.2, 5.2))),
              (1.5, P((47.4, 5), (47, 1), (48, .3), (49.4, 1.6))),
              (1.3, P((53.4, 4.6), (52.6, 5.8), (51, 5), (50.1, 2.6), (50.8, .4), (52.4, .3), (54.6, 2.4))),
              (1.3, P((57.4, 5.6), (55.8, 5), (54.9, 2.6), (55.6, .5), (57.4, .8), (58.6, 3), (57.8, 5.4), (59.6, 5.4)))]
    fino = [(1.7, P((47.6, 8.6), (48.2, 9.2))), (1.8, [(32.4, 13.2), (34.4, 10.6)])]
    cheio = G.traco(72, 40, tracos + fino)
    largo = G.traco(72, 40, [(e + .6, p) for e, p in tracos + fino])
    for x, y in largo:
        if m[y][x] in (1, 9, 10):
            m[y][x] = 5
    for x, y in cheio:
        m[y][x] = 3 if (x, y - 1) in cheio or (x - 1, y) in cheio else 4


def tudo(G):
    ROM, dados, meias = G.ROM, G.dados, G.meias
    XIS = ROM[LETRAS + 0x1B * 32:LETRAS + 0x1C * 32]          # X: lugar vazio da folha

    # ------------------------------------------------- tela do cabo: letras soltas (x, desenho)
    ONDE = {'E': 0x08, 'R': 0x09, 'O': 0x0A, 'P': 0x0B, 'S': 0x0C, 'T': 0x0D, 'H': 0x0E, 'A': 0x30, 'C': 0x34, 'N': 0x39, 'D': 0x3C}
    frase = lambda x, t: bytes(v for i, c in enumerate(t) if c != ' ' for v in (x + i * 8, ONDE[c])) + b'\xff'
    assert ROM[0x33D7B0:0x33D7B4] == bytes([0x10, 0x0B, 0x18, 0x09]) and ROM[0x33D7D8] == 0x10
    novo = frase(8, 'APERTE START') + frase(0x1C, 'CHECANDO')
    assert len(novo) == 0x33D7D8 - 0x33D7B0
    dados(GRUPO, 0x33D7B0, novo)
    segundo = 0x33D7B0 + len(frase(8, 'APERTE START'))
    assert struct.unpack_from('<2I', ROM, 0x33D81C) == (0x0833D7B0, 0x0833D7C6)
    meias(GRUPO, 0x33D820, [segundo & 0xFFFF, 0x0800 | segundo >> 16])

    # ------------------------------------------------- menu: O e H na mesma letra das outras
    O = ['........', '........', '........', '........', '........', '........', '..71117.', '.714441.', '7146641.', '1451541.',
         '1441441.', '1441541.', '1441441.', '1434417.', '714417..', '.7117...']
    H = ['........', '........', '........', '........', '........', '........', '..717717', '..141141', '.7147147', '.146141.',
         '.144441.', '.144441.', '71471417', '1431431.', '1417141.', '117.117.']
    A = [''.join(G.HEX[v] for v in l) for l in G.tile(LETRAS, 0x12)]          # A com acento (so a metade de cima)
    A[2:5] = ['.....11.', '....141.', '....11..']
    for desenho, ks in ((O, (0x14, 0x2F)), (H, (0x15, 0x30)), (A, (0x16,))):
        for n, k in enumerate(ks):
            em = LETRAS + k * 32
            assert ROM[em:em + 32] == XIS                     # lugar que o jogo nunca usa
            linhas = [[G.HEX.index(c) for c in l] for l in desenho[n * 8:n * 8 + 8]]
            dados(GRUPO, em, b''.join(bytes(l[i] | l[i + 1] << 4 for i in range(0, 8, 2)) for l in linhas), 0x06000000 + k * 32)

    # ------------------------------------------------- as duas placas
    velha, tam = abre(ROM, FOLHA)
    nova = bytearray(velha)
    m = junta(velha, BATALHA, 80, 32)
    placa_batalha(m)
    separa(nova, BATALHA, m)
    n = junta(velha, CLASSICO, 72, 40)
    placa_classico(G, n)
    separa(nova, CLASSICO, n)
    # a arvore do original nao tem todos os pares de cores: usa o mais proximo
    tem = set(arvore(ROM, FOLHA).values())
    for i, v in enumerate(nova):
        if v not in tem:
            nova[i] = min(tem, key=lambda t: abs((t & 15) - (v & 15)) + abs((t >> 4) - (v >> 4)) + 99 * ((t & 15 == 0) != (v & 15 == 0)) + 99 * ((t >> 4 == 0) != (v >> 4 == 0)))
    if getattr(G, 'MOSTRA', 0):
        G.placas = (junta(nova, BATALHA, 80, 32), junta(nova, CLASSICO, 72, 40))
    comp = fecha(ROM, FOLHA, bytes(nova))
    print('placas do multijogador', len(comp), 'de', tam)
    if len(comp) > tam:                                       # apaga os dois X de lugares vazios
        for k in range(len(nova) // 32):
            if k in (0x24F, 0x26F):
                nova[k * 32:k * 32 + 32] = bytes(32)
        comp = fecha(ROM, FOLHA, bytes(nova))
        print('  sem os X:', len(comp))
    assert len(comp) <= tam
    dados(GRUPO, FOLHA, comp + ROM[FOLHA + len(comp):FOLHA + tam])
    for k in range(len(nova) // 32):
        a, b = velha[k * 32:k * 32 + 32], bytes(nova[k * 32:k * 32 + 32])
        if a != b and any(b):
            G.grupos.setdefault(GRUPO, []).append((0, 0x06010000 + k * 32, 0, b + bytes(a)))

    # ------------------------------------------------- opcoes da batalha
    OPC = 'opcoes da batalha'

    def quadradinho(k, m, x, y):
        em = LETRAS + k * 32
        dados(OPC, em, b''.join(bytes(l[x + i] | l[x + i + 1] << 4 for i in range(0, 8, 2)) for l in m[y:y + 8]), 0x06000000 + k * 32)

    ALTAS = (('NIVEL', 3, list(range(0x100, 0x106)), 0), ('FOGO', 4, list(range(0x106, 0x10E)), 0),
             ('VANTAGEM', 5, [0x10E, 0x10F, *range(0x120, 0x126)], 0))
    for frase_, cor, cima, _ in ALTAS:
        pecas = [(i * 8 + 1, 7, GRANDE[c]) for i, c in enumerate(frase_)]
        if frase_ == 'NIVEL':
            pecas.append((8 + 3, 3, '..## .##.'))
        m = pinta(len(cima) * 8, 16, pecas, cor, 6, False)
        for i, k in enumerate(cima):
            quadradinho(k, m, i * 8, 0)
            quadradinho(k + 0x10, m, i * 8, 8)

    # as respostas: seis lugares de EASY e HARD e sete vazios no fim da folha
    livres = [0x126, 0x127, 0x128, 0x129, 0x137, 0x138, *range(0x139, 0x140)]
    assert all(ROM[LETRAS + k * 32:LETRAS + k * 32 + 32] == bytes(32) for k in livres[6:])
    N, O, M, L, nada = 0x12A, 0x12B, 0x12D, 0x12F, 0xBF

    def novas(largura, pecas):
        m = pinta(largura * 8, 8, pecas, 1, 2, True)
        ks = [livres.pop(0) for _ in range(largura)]
        for i, k in enumerate(ks):
            quadradinho(k, m, i * 8, 0)
        return ks

    letra = lambda c: novas(1, [(1, 0 if len(c) > 1 else 1, BAIXA[c])])[0]
    F, A, C, I, S, AO = (letra(c) for c in ('F', "A'", 'C', 'I', 'S', 'A~'))
    x, pecas = 1, []
    for c in ('D', 'i', 'F', "i'", 'C', 'i', 'L'):
        pecas.append((x, 0 if len(c) > 1 else 1, BAIXA[c]))
        x += (2 if c[0] == 'i' else 6) + 2
    dificil = novas(6, pecas)
    cor = lambda ks: [k if k == nada else 0xE000 | k for k in ks]
    assert struct.unpack_from('<6H', ROM, 0x33D8A0) == (0xE126, 0xE127, 0xE128, 0xE129, nada, nada)
    assert struct.unpack_from('<6H', ROM, 0x33D8C4) == (0xE12A, 0xE12B, nada, 0xE129, 0xE126, 0xE128)
    meias(OPC, 0x33D8A0, cor([F, A, C, I, L, nada]))
    meias(OPC, 0x33D8B8, cor(dificil))
    meias(OPC, 0x33D8C4, cor([N, AO, O, S, I, M]))

    # ------------------------------------------------- avisos do cabo (mesmo espaco dos originais)
    ONDE.update({'M': 0x3A, 'I': 0x36})
    centro = lambda t, x=120: frase(x - len(t) * 4, t)   # no lugar do aviso original
    avisos = [centro('ESPERE', 60), centro('ERRO'), centro('TRANSMITINDO DADOS')]
    assert ROM[0x33D7D8:0x33D7DA] == b'\x10\x0b' and struct.unpack_from('<3I', ROM, 0x33D824) == (0x0833D7D8, 0x0833D7EE, 0x0833D7FA)
    onde, novo = [], b''
    for a in avisos:
        onde.append(0x0833D7D8 + len(novo))
        novo += a + bytes(len(a) & 1)
    assert len(novo) <= 0x33D81C - 0x33D7D8
    dados(GRUPO, 0x33D7D8, novo.ljust(0x33D81C - 0x33D7D8, b'\xff'))
    dados(GRUPO, 0x33D824, struct.pack('<3I', *onde))
