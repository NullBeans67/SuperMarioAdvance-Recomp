"""Letreiros de fim de fase (1.0.9). Chamado por gera.py depois de fases.py.

COURSE CLEAR ! -> FASE COMPLETA!  (o CLEAR do Mario Bros. fica em fases.py)
O jogo so tem lugar para nove letras e repete C, R e E em posicoes fixas; por isso a
frase e escrita por src/traducao.cpp (letreiro), a cada quadro, com P e T em quadradinhos vazios.
"""
B, PASSO = 0x32BD10, 0x240                       # seis quadros de brilho, nove letras de 8 x 16
FRASE = 'FASE COMPLETA!'                         # 14 lugares
NOVAS = {'F': ['111111', '111111', '11....', '11....', '11111.', '11111.', '11....', '11....', '11....', '11....', '11....'],
         'M': ['11...11', '111.111', '1111111', '1111111', '11.1.11', '11.1.11', '11...11', '11...11', '11...11', '11...11', '11...11'],
         'P': ['11111.', '111111', '11..11', '11..11', '11..11', '111111', '11111.', '11....', '11....', '11....', '11....'],
         'T': ['111111', '111111'] + ['..11..'] * 9}
ONDE = {'C': 0, 'O': 1, 'F': 2, 'S': 3, 'E': 4, 'L': 5, 'A': 6, 'M': 7, '!': 8, 'P': 9, 'T': 10}


def quadros(g):
    """Os cinco desenhos do brilho, pela mesma regra das letras do jogo."""
    s = {(x + 1, y + 2) for y, l in enumerate(g) for x, c in enumerate(l) if c == '1'}
    pontos = {p for p in s if (p[0] in (1, 4, 5, 7)) == (p[1] // 2 % 2 == 1)}
    borda = {(x + a, y + b) for x, y in s for a in (-1, 0, 1) for b in (-1, 0, 1)
             if 0 <= x + a < 8 and 0 <= y + b < 16} - s
    return [{p: 1 for p in pontos if p[1] % 2}, {p: 1 for p in pontos},
            {p: 1 for p in s if p[1] % 2 == 0 or p in pontos},
            {**{p: 15 for p in borda}, **{p: 1 for p in s}},
            {**{p: 1 for p in borda}, **{(x, y): 15 if (x, y - 1) in s else 2 for x, y in s}}]


def tudo(G):
    ROM, dados = G.ROM, G.dados

    def bytes_do(d):
        return bytes(d.get((x, y), 0) | d.get((x + 1, y), 0) << 4 for y in range(16) for x in range(0, 8, 2))

    # confere a regra com letras que o jogo ja tem
    for k in (1, 4, 5):
        em = B + 3 * PASSO + k * 64
        px = [[(ROM[em + y * 4 + x // 2] >> (x % 2 * 4)) & 15 for x in range(8)] for y in range(16)]
        q = quadros([''.join('1' if p == 1 else '.' for p in l[1:]) for l in px[2:13]])
        iguais = [bytes_do(q[f]) == ROM[B + f * PASSO + k * 64:B + f * PASSO + k * 64 + 64] for f in range(5)]
        print('regra do brilho', k, iguais)
    # nada do cenario usa 0x376 a 0x379
    assert not any(ROM[0x2F413C + 0x364 * 32:0x2F413C + 0x37A * 32])
    extra = bytearray(6 * 128)
    for c, g in NOVAS.items():
        for f, d in enumerate(quadros(g)):
            b = bytes_do(d)
            if ONDE[c] < 9:
                dados('fim de fase', B + f * PASSO + ONDE[c] * 64, b)
            else:
                i = f * 128 + (ONDE[c] - 9) * 64
                extra[i:i + 64] = b
    assert len(FRASE) == 14
    G.letreiro = (bytes(extra), [0xF364 + ONDE[c] * 2 if c != ' ' else 0xBF for c in FRASE])

def perfeito(G):
    """PERFECT -> PERFEITO: o cartaz dos 40 ovos no Desafio Yoshi (192 x 64, sprites)."""
    ROM, B = G.ROM, 0x322A9C                     # folha dos sprites, tile 0 = 0x06010000
    em = lambda x, y: B + (0xE0 + y // 8 * 32 + x // 8) * 32 + y % 8 * 4 + x % 8 // 2
    v = [[(ROM[em(x, y)] >> (x % 2 * 4)) & 15 for x in range(192)] for y in range(64)]
    faixa = [max(set(l), key=l.count) for l in ([v[y][x] for x in range(16, 25)] for y in range(64))]
    # P, E, R, F e E sao os do jogo; P e R ficam 5 colunas mais estreitos cada um
    fora = {17, 19, 21, 34, 36, 69, 71, 73, 86, 88}
    n = [[p for x, p in enumerate(l[:134]) if x not in fora] for l in v]
    X, L = 124, 56                               # espaco de I, T e O
    fundo = {0, 3, 5, 10, 13}
    f = [[0] * 192 for _ in range(64)]
    for y in range(64):
        for x in range(192):
            p = v[y][x]
            f[y][x] = p if p in fundo else 0 if y < 1 else 13 if y in (1, 2) else 3 if y < 5 else \
                5 if y < 55 else 3 if y < 59 else 13 if y < 61 else 0
    tinta = set()
    for y in range(6, 56):
        tinta |= {(x, y) for x in range(2, 11)}                                        # I
        tinta |= {(x, y) for x in (range(13, 32) if y < 20 else range(18, 27))}        # T
        for x in range(33, 54):                                                        # O
            a, b = (x - 43) / 10.4, (y - 30.5) / 25.2
            if abs(a) ** 2.6 + abs(b) ** 2.6 <= 1 and not (abs(a) * 10.4 / 3.2) ** 2 + ((y - 30.5) / 13) ** 2 <= 1:
                tinta.add((x, y))
    tinta -= {(x, y) for x, y in tinta if y == 6 and x < 7}          # topo inclinado, como nas outras
    borda = {(x + a, y + b) for x, y in tinta for a in (-2, -1, 0, 1, 2) for b in (-2, -1, 0, 1, 2)
             if abs(a) + abs(b) < 4} - tinta
    for y in range(64):
        l = []
        for x in range(L):
            if (x, y) in tinta:
                c = faixa[y]
                if y < 9 and (x, y - 1) in borda:
                    c = 1 if x % 9 in (4, 5) else 6
                elif (x + 1, y) in borda and y > 9:
                    c = 8
            else:
                c = 2 if (x, y) in borda else f[y][X + x]
            l.append(c)
        n[y] = n[y] + l + v[y][X + L:]
        assert len(n[y]) == 192
    for t in range(8 * 24):
        c, r = t % 24, t // 24
        k = 0xE0 + r * 32 + c
        b = bytes(n[r * 8 + y][c * 8 + x] | n[r * 8 + y][c * 8 + x + 1] << 4 for y in range(8) for x in range(0, 8, 2))
        if b != ROM[B + k * 32:B + k * 32 + 32]:
            G.dados('desafio do Yoshi', B + k * 32, b, 0x06010000 + k * 32)
