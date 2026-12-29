"""Textos do final do jogo (terceira etapa). Chamado por gera.py.

CAST -> ELENCO, The End -> Fim, SCORE -> PONTOS, PRESS START -> APERTE START e a
caixa SAVE AND QUIT / QUIT -> SALVAR E SAIR / SAIR.
"""


def tudo(G):
    tile, dados, meias, le16, monta, contorno, poe = G.tile, G.dados, G.meias, G.le16, G.monta, G.contorno, G.poe
    F = 0x30D884                                 # letras e desenhos brancos do final

    def grava(grupo, k, t):
        dados(grupo, F + k * 32, b''.join(bytes(t[y][x] | t[y][x + 1] << 4 for x in range(0, 8, 2)) for y in range(8)),
              0x06010000 + k * 32)

    def sprites(em, s, ram):
        # um por um: o quarto valor de cada sprite, na memoria, e de outro uso do aparelho
        for i, e in enumerate(s):
            meias('final', em + i * 8, e, ram + i * 8)

    def cel(m, c, l=0):
        return [m[l * 8 + y][c * 8:c * 8 + 8] for y in range(8)]

    def vazio(k):
        assert not any(map(any, tile(F, k))), hex(k)

    velho = {k: tile(F, k) for k in list(range(0xC8, 0xF0)) + list(range(0x140, 0x1C0))}

    # -------------------------------------------------------------- PRESS START -> APERTE START
    letra = dict(zip('PREST', (0x1B0, 0x1B1, 0x1B2, 0x1B3, 0x1B5)))
    letra['A'] = 0x1B6
    for i, c in enumerate('APERTES'):            # APERTE em tres sprites de 16 x 8; START reaproveita
        grava('final', 0x1B0 + i, velho[letra[c]])
    em = 0x3B7890
    assert [le16(em + i * 8, 3) for i in (0, 9)] == [[0x90, 0x58, 0x1B0], [0x90, 0xA8, 0x1B8]]
    s = [[0x4090, 0x50 + i * 16, 0x1B0 + i * 2] for i in range(3)]
    s += [[0x90, 0x88 + i * 8, k] for i, k in enumerate((0x1B6, 0x1B4, 0x1B0, 0x1B3, 0x1B4))]
    s += [s[-1]] * 2
    sprites(em, s, 0x03005988)

    # -------------------------------------------------------------- SCORE -> PONTOS (e TOP-SCORE -> TOP PONTOS)
    P = {'P': ['1111.', '11.11', '1111.', '11...', '11...'], 'o': ['.111.', '11.11', '11.11', '11.11', '.111.'],
         'N': ['11..11', '111.11', '111111', '11.111', '11..11'], 'T': ['1111', '.11.', '.11.', '.11.', '.11.'],
         'S': ['.1111', '11...', '.111.', '...11', '1111.']}
    m = [[0] * 40 for _ in range(8)]
    poe(m, monta(P, 'PoNToS', 1), 4, 2)
    m = contorno(m, (1,), 2)
    for i, k in enumerate((0x1BD, 0x19E, 0x19F, 0x1BE, 0x1BF)):
        grava('final', k, cel(m, i))
    # "TOP" sai de 0x19A-0x19C para quadradinhos que ninguem usa; o hifen some
    em = 0x3B7850
    assert [le16(em + i * 8, 3) for i in range(4)] == [[0x80, 0x30 + 8 * i, 0x19A + i] for i in range(4)]
    s = []
    for i, k in enumerate((0x147, 0x167, 0x16B, 0x17A)):
        grava('final', k, velho[0x19A + i] if i < 3 else cel(m, 0))
        s.append([0x80, 0x30 + 8 * i, k])
    sprites(em, s, 0x03005948)

    # -------------------------------------------------------------- CAST -> ELENCO
    for k, c in ((0x1B7, 0xCC), (0x1B8, 0xEB), (0x19A, 0xCC), (0x19B, 0xED)):
        grava('final', k, velho[c])
    em = 0x349B20
    assert le16(em, 3) == [0x48, 0x18, 0x24CA] and le16(em + 24, 3) == [0x48, 0x48, 0x253F]
    meias('final', em, [0x4048, 0x1C, 0x25B7, 0, 0x4048, 0x2C, 0x259A, 0, 0x48, 0x3C, 0x24CA, 0, 0x48, 0x44, 0x24EE, 0], 0x03005780)

    # -------------------------------------------------------------- The End -> Fim (a mao, com a animacao da escrita)
    # ordem em que cada quadradinho (coluna, linha) recebe os desenhos da animacao
    ORDEM = {(0, 0): [0x140, 0x141, 0x142, 0x143], (1, 0): [0x144, 0x145, 0x146, 0x148], (0, 1): [0x14A, 0x14B],
             (1, 1): [0x149, 0x14C, 0x14D, 0x161], (2, 0): [0x14E, 0x160, 0x162],
             (2, 1): [0x14F, 0x163, 0x164, 0x165, 0x168, 0x16A], (3, 1): [0x166, 0x169, 0x16C],
             (4, 0): [0x16D, 0x16F, 0x150, 0x152], (5, 0): [0x16E], (4, 1): [0x151, 0x153, 0x154, 0x155, 0x156],
             (5, 1): [0x157, 0x158, 0x159, 0x15A], (6, 1): [0x15B, 0x15C, 0x15D, 0x15E],
             (7, 0): [0x173, 0x175, 0x177], (7, 1): [0x15F, 0x170, 0x171, 0x172, 0x174, 0x176, 0x178]}
    # tracos da palavra, na ordem da caneta (64 x 16; sem tinta em x 24-31 e 48-55 acima de y 8)
    TRACOS = [[(2, 5), (3, 3), (5, 2), (8, 2), (12, 3), (16, 3), (20, 2), (22, 1)],
              [(14, 3), (13, 6), (12, 9), (10, 12), (8, 14), (5, 15), (2, 14), (1, 12), (3, 11)],
              [(8, 9), (11, 8), (15, 8), (18, 7), (18, 10)],
              [(25, 13), (28, 12), (31, 10), (33, 8), (32, 11), (32, 13), (33, 14), (35, 14), (38, 12), (40, 10), (42, 8)],
              [(42, 8), (42, 14)], [(42, 11), (44, 9), (46, 8), (48, 9), (48, 14)],
              [(48, 11), (50, 9), (52, 8), (54, 9), (54, 12), (55, 14), (57, 14), (60, 12), (62, 10)],
              [(35, 4), (36, 4)], [(35, 5), (36, 5)]]
    tinta = []
    for l in TRACOS:
        for (a, b), (c, d) in zip(l, l[1:]):
            n = max(abs(c - a), abs(d - b), 1)
            for i in range(n + 1):
                p = (round(a + (c - a) * i / n), round(b + (d - b) * i / n))
                if p not in tinta:
                    tinta.append(p)
    for (c, l), ks in ORDEM.items():
        meus = [p for p in tinta if (p[0] // 8, p[1] // 8) == (c, l)]
        for i, k in enumerate(ks, 1):
            t = [[0] * 8 for _ in range(8)]
            for x, y in meus[:-(-len(meus) * i // len(ks))]:
                t[y - l * 8][x - c * 8] = 1
            grava('final', k, t)
    assert all((x // 8, y // 8) in ORDEM for x, y in tinta), [p for p in tinta if (p[0] // 8, p[1] // 8) not in ORDEM]
    if getattr(G, 'MOSTRA', 0):
        print('\n'.join(''.join('#' if (x, y) in tinta else '.' for x in range(64)) for y in range(16)))

    # -------------------------------------------------------------- SAVE AND QUIT / QUIT -> SALVAR E SAIR / SAIR
    # usa as letras da pausa (ja em portugues) e a palavra SAIR em quatro quadradinhos vazios
    velhas = dict(zip('SAVEQUITRY', G.R(8, 10)))
    for i, c in enumerate('SAIR'):
        vazio(0x1B9 + i)
        grava('final', 0x1B9 + i, tile(G.PAUSA, velhas[c]))
    em = 0x3B78E8
    assert le16(em, 3) == [0x4040, 0x4048, 0x7308] and le16(em + 32, 3) == [0x4058, 0x4048, 0x730C]
    meias('pausa', em, [0x4040, 0x4048, 0x7000 | 0x300 | G.SALV, 0, 0x4040, 0x68, 0x7300 | G.AR, 0, 0x40, 0x80, 0x7300 | G.EG, 0,
                        0x4040, 0x4090, 0x71B9, 0, 0x4058, 0x4048, 0x71B9, 0], 0x03005908)
