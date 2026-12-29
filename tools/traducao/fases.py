"""Textos das fases e do Mario Bros. Classic (segunda etapa). Chamado por gera.py.

Para trocar um texto, mude a frase na secao da tela; os assert avisam se nao couber.
"""
import struct
from huffman import abre, fecha


def tudo(G):
    ROM, tile, tela, dados, meias, le16 = G.ROM, G.tile, G.tela, G.dados, G.meias, G.le16
    poe, contorno, monta, grupos, HEX = G.poe, G.contorno, G.monta, G.grupos, G.HEX

    def bytes_do(m, x, y):
        return b''.join(bytes(m[y + j][x + i] | m[y + j][x + i + 1] << 4 for i in range(0, 8, 2)) for j in range(8))

    def tiles(grupo, m, onde):
        """onde: {(coluna, linha): (endereco na ROM, tile na memoria de video ou None)}"""
        for (c, l), (em, k) in onde.items():
            dados(grupo, em, bytes_do(m, c * 8, l * 8), 0x06000000 + k * 32 if k is not None else 0)

    def so_ram(grupo, ram, velho, novo):
        """Copia que so existe na memoria (desenho comprimido na ROM): serve a estados antigos."""
        if velho != novo:
            grupos.setdefault(grupo, []).append((0, ram, 0, bytes(novo) + bytes(velho)))

    def vazia(cel, lin, cor=0):
        return [[cor] * (cel * 8) for _ in range(lin * 8)]

    # -------------------------------------------------------------- MUNDO e PONTOS
    P = {'M': ['11...11', '111.111', '1111111', '11.1.11', '11...11'], 'U': ['11..11'] * 4 + ['.1111.'],
         'N': ['11..11', '111.11', '111111', '11.111', '11..11'], 'D': ['11111.', '11..11', '11..11', '11..11', '11111.'],
         'O': ['.1111.', '11..11', '11..11', '11..11', '.1111.'], 'P': ['1111.', '11.11', '1111.', '11...', '11...'],
         'o': ['.111.', '11.11', '11.11', '11.11', '.111.'], 'T': ['1111', '.11.', '.11.', '.11.', '.11.'],
         'S': ['.1111', '11...', '.111.', '...11', '1111.']}

    def placar(frase, x):
        m = vazia(5, 1)
        g = monta(P, frase, 1)
        assert x + len(g[0]) < 40, frase
        poe(m, g, x, 2)
        return contorno(m, (1,), 2)
    mundo, pontos = placar('MUNDO', 3), placar('PoNToS', 3)
    for grupo, onde_m, onde_p in (
            ('placar', [(0x2FACDC + i * 32, 0x35D + i) for i in range(5)], [(0x2FAA7C + i * 32, 0x34A + i) for i in range(5)]),
            ('tela antes da fase', [(0x2F337C + i * 32, 0x30 + i) for i in range(3)] + [(0x2F353C + i * 32, 0x3E + i) for i in range(2)],
             [(0x2F497C + i * 32, 0xE0 + i) for i in range(4)] + [(0x2F4A3C, 0xE6)]),
            ('fim de jogo', [(0x33AB90 + i * 32, 0x10B + i) for i in range(5)], [(0x33AD90 + i * 32, 0x11B + i) for i in range(5)])):
        tiles(grupo, mundo, {(i, 0): e for i, e in enumerate(onde_m)})
        tiles(grupo, pontos, {(i, 0): e for i, e in enumerate(onde_p)})

    # -------------------------------------------------------------- W1 -> M1
    def eme(em, k, sombra, fundo, y0, cels):
        """O W grande vira M: a tinta e virada de cabeca para baixo e o contorno refeito."""
        m = [[p for c in range(3) for p in tile(em + (l * 16 + c) * 32, 0)[y]] for l in range(2) for y in range(8)]
        tinta = {(x, y) for y, l in enumerate(m) for x, p in enumerate(l) if p == 1}
        a, b = min(y for _, y in tinta), max(y for _, y in tinta)
        n = [[fundo] * 24 for _ in range(16)]
        for x, y in tinta:
            n[a + b - y][x] = 1
        n = contorno(n, (1,), 4)
        o = [l[:] for l in n]
        for y in range(16):
            for x in range(24):
                if n[y][x] == fundo and any(0 <= x - i < 24 and y >= j and n[y - j][x - i] in (1, 4) for i, j in ((1, 0), (0, 1), (1, 1))):
                    o[y][x] = sombra
        return o, {(c, l): (em + (l * 16 + c) * 32, k + l * 16 + c) for c in range(3) for l in range(2)}
    m, onde = eme(0x2F31DC - 0x460 + 0x23 * 32, 0x23, 3, 7, 0, 3)
    tiles('mapa', m, onde)
    m, onde = eme(0x32249C - 0x1200 + 0x96 * 32, 0x96, 15, 7, 0, 3)
    tiles('desafio do Yoshi', m, onde)

    # -------------------------------------------------------------- letreiros altos (serifa, base em arco)
    # (topo, meio, base); no meio, '!' marca linha de altura fixa e o resto estica
    ALTO = {
        'A': (['...##...', '...##...'], ['..#.##..', '..#.##..', '!.######.', '.#...##.'], ['###.####']),
        'B': (['######.', '.##..##'], ['.##..##', '!.#####.', '.##..##'], ['.##..##', '######.']),
        'C': (['..###.', '.#...#', '##...#'], ['##....'], ['##...#', '.#...#', '..###.']),
        'D': (['######..', '.##..##.'], ['.##...##'], ['.##..##.', '######..']),
        'E': (['#######', '.##...#'], ['.##....', '!.##.#..', '!.####..', '!.##.#..', '.##....'], ['.##...#', '#######']),
        'F': (['#######', '.##...#'], ['.##....', '!.##.#..', '!.####..', '!.##.#..', '.##....'], ['.##....', '####...']),
        'G': (['..###..', '.#...#.', '##...#.'], ['##.....', '!##.####', '##...##'], ['##...##', '.#..###', '..###.#']),
        'H': (['###.####', '.#...##.'], ['.#...##.', '!.######.', '.#...##.'], ['.#...##.', '###.####']),
        'I': (['####'], ['.##.'], ['####']),
        'J': (['..####'], ['...##.'], ['##.##.', '##.##.', '.###..']),
        'L': (['####..'], ['.##...'], ['.##..#', '######']),
        'M': (['###...###'], ['.###.###.', '.#.##.##.', '.#..#.##.', '.#....##.'], ['###..####']),
        'm': (['##...###'], ['.##.###.', '.#.#.##.', '.#.#.##.', '.#...##.'], ['###.####']),
        'N': (['###..###'], ['.###..#.', '.#.##.#.', '.#..###.', '.#...##.'], ['###...#.']),
        'O': (['..###..', '.#...#.'], ['##...##'], ['.#...#.', '..###..']),
        'o': (['..##..', '.#..#.'], ['##..##'], ['.#..#.', '..##..']),
        'S': (['..###.#', '.#...##', '##....#'], ['##.....', '!.###...', '!..####.', '!....###', '.....##'], ['#....##', '##...#.', '#.###..']),
        'T': (['######', '######', '#.##.#'], ['..##..'], ['.####.']),
        'U': (['####.###', '.##...#.'], ['.##...#.'], ['.##...#.', '..####..']),
        'u': (['##.##.'], ['##.##.'], ['##.##.', '.##.##']),
        'n': (['##.##.', '.##.##'], ['.##.##'], ['.##.##']),
        'd': (['....###', '.....##'], ['.....##'], ['.....##'])}

    def alto(m, frase, x, y0, altura, folga, espaco, cor, sobe={}):
        """Desenha a frase; altura(x) da a base de cada coluna."""
        for n, c in enumerate(frase):
            if c == ' ':
                x += espaco
                continue
            topo, meio, base = ALTO[c]
            larg = len(topo[0])
            fixas = sum(l[0] == '!' for l in meio)
            tinta = set()
            y1 = y0 + sobe.get(n, 0)
            for i in range(larg):
                centro = altura(x + larg // 2)     # dentro da letra a rampa e mais suave
                h = centro + round((altura(x + i) - centro) * .6) - (y1 - y0)
                livre = h - len(topo) - len(base) - fixas
                elast = len(meio) - fixas
                col, e = [l[i] for l in topo], 0
                for l in meio:
                    if l[0] == '!':
                        col.append(l[1 + i])
                    else:
                        e += 1
                        col += [l[i]] * (livre * e // elast - livre * (e - 1) // elast)
                col += [l[i] for l in base]
                tinta |= {(i, j) for j, p in enumerate(col) if p == '#'}
            for i, j in tinta:
                m[y1 + j][x + i] = cor(j / altura(x + i), (i + 1, j) in tinta, (i - 1, j) in tinta)
            x += larg + folga
        return x - folga

    degrade = lambda t, d, e: 7 if t < .1 else 6 if t < .25 else 5 if t < .55 else 6 if t < .8 else 7

    # GAME OVER -> FIM DE JOGO
    m = vazia(12, 3)
    X = 9                                        # pedido de Viny: a Birdo fica em cima de DE
    arco = lambda x: 15 + round(7 * ((x - X - 43) / 44) ** 2)
    fim = alto(m, 'FIM DE JOGO', X, 0, arco, 1, 4, degrade)
    assert fim <= 88
    print('FIM DE JOGO', fim)
    B = 0x33B030
    onde = {(c, l): (B + (l * 16 + c) * 32, 0xC0 + l * 16 + c) for c in range(11) for l in range(2)}
    onde.update({(c, 2): (B + (12 + c) * 32, 0xCC + c) for c in range(4)})
    onde.update({(7 + c, 2): (B + (27 + c) * 32, 0xDB + c) for c in range(5)})
    assert not any(p for y, l in enumerate(m) for x, p in enumerate(l) if (x // 8, y // 8) not in onde)
    tiles('fim de jogo', m, onde)

    # WARP -> ATALHO, World -> Mundo
    B = 0x33C030 - 0xC0 * 32
    m = vazia(6, 3)
    alto(m, 'ATALHo', 0, 0, lambda x: 23, 1, 0, degrade)
    tiles('atalho', m, {(c, l): (B + (0xC0 + l * 16 + c) * 32, 0xC0 + l * 16 + c) for c in range(6) for l in range(3)})
    m = vazia(5, 3)
    alto(m, 'm', 0, 0, lambda x: 23, 1, 0, degrade)
    alto(m, 'u', 9, 11, lambda x: 12, 1, 0, degrade)
    alto(m, 'n', 16, 11, lambda x: 12, 1, 0, degrade)
    alto(m, 'd', 24, 0, lambda x: 23, 1, 0, degrade)
    poe(m, ['.6666.', '66..6.', '66....', '55....', '55....', '55....', '55....', '66....', '66....', '66..6.', '77..7.', '.777..'], 24, 11)
    alto(m, 'o', 32, 11, lambda x: 12, 1, 0, degrade)
    livres = [0xEC, 0xED, 0xF4, 0xCD, 0xCE, 0xCF, 0xEB, 0xF5, 0xDD, 0xDE, 0xDF, 0xFB]
    celas = [(0, 0), (3, 0)] + [(c, l) for l in (1, 2) for c in range(5)]
    assert not any(p for y, l in enumerate(m) for x, p in enumerate(l) if (x // 8, y // 8) not in celas)
    lugar = dict(zip(celas, livres))
    tiles('atalho', m, {c: (B + k * 32, k) for c, k in lugar.items()})
    for l in range(3):
        em = 0x2FDC24 + ((9 + l) * 32 + 8) * 2
        assert le16(em, 1)[0] == 0x20C0 + l * 16
        meias('atalho', em, [0x20BF] + [0x2000 | lugar.get((c, l), 0xBF) for c in range(5)], 0x0600F800 + em - 0x2FDC24)

    # BONUS CHANCE -> CHANCE BONUS (com acento)
    def abre_mapa(em):
        s, r = em, []
        while True:
            n, em = le16(em, 1)[0], em + 2
            if not n:
                return r, em - s
            q = 1 if n & 0x8000 else n
            r += le16(em, q) * ((n & 0x7FFF) if n & 0x8000 else 1)
            em += 2 * q

    def fecha_mapa(r):
        """Menor codificacao possivel (repeticao ou trecho solto)."""
        n = len(r)
        melhor, rep = [0] * (n + 1), [0] * (n + 1)
        passo = [None] * n
        custo = [(1 << 30, None)] * (n + 1)
        solto = [1 << 30] * (n + 1)
        custo[n] = (1, None)
        for i in range(n - 1, -1, -1):
            rep[i] = 1 + (rep[i + 1] if i + 1 < n and r[i + 1] == r[i] else 0)
            op = [(2 + custo[i + rep[i]][0], (True, rep[i]))]
            for q in range(1, min(n - i, 64) + 1):
                op.append((1 + q + custo[i + q][0], (False, q)))
            custo[i] = min(op, key=lambda a: a[0])
        o, i = [], 0
        while i < n:
            r_, q = custo[i][1]
            o += [0x8000 | q, r[i]] if r_ else [q] + r[i:i + q]
            i += q
        return o + [0]

    def grava_mapa(grupo, em, novo, ram, linhas):
        velho, tam = abre_mapa(em)
        assert len(velho) == len(novo)
        o = fecha_mapa(novo)
        assert len(o) * 2 <= tam, (len(o) * 2, tam)
        meias(grupo, em, o + le16(em + len(o) * 2, tam // 2 - len(o)))
        for y in linhas:
            a, b = velho[y * 32:y * 32 + 32], novo[y * 32:y * 32 + 32]
            so_ram(grupo, ram + y * 64, struct.pack('<32H', *a), struct.pack('<32H', *b))

    mapa, _ = abre_mapa(0x3BB5AC)
    m = vazia(12, 4, 2)
    corb = lambda t, d, e: 7 if e and not d else 5
    base = lambda x: 15 + round(14 * abs((x - 47) / 46) ** 3.4)
    alto(m, 'CHANCE BONUS', 2, 0, base, 1, 4, corb, {8: 4})
    x0 = 2 + 7 * 1 + 6 + 8 + 8 + 8 + 6 + 7 - 1 + 4 + 7 + 1      # coluna do O de BONUS
    poe(m, ['..55..', '.5..5.'], x0, 1)
    livres = list(range(0x2046, 0x2069))
    novos, onde = {}, {}
    for l in range(4):
        for c in range(12):
            b = bytes_do(m, c * 8, l * 8)
            if any(m[l * 8 + j][c * 8 + i] != 2 for i in range(8) for j in range(8)):
                k = livres.pop(0)
                onde[c, l] = (0x339230 + (k & 0x3FF) * 32, k & 0x3FF)
                novos[c, l] = k
            else:
                novos[c, l] = 0xBD
    print('CHANCE BONUS: sobram', len(livres))
    tiles('roleta', m, onde)
    novo = mapa[:]
    for (c, l), k in novos.items():
        assert mapa[(2 + l) * 32 + 9 + c] & 0x3FF in range(0x46, 0x69) or mapa[(2 + l) * 32 + 9 + c] == 0xBD
        novo[(2 + l) * 32 + 9 + c] = k
    grava_mapa('roleta', 0x3BB5AC, novo, 0x0600F800, range(2, 6))

    # frases da roleta: letra = 0xCA + posicao; A-til e O-circunflexo em dois tiles vazios
    cod = {c: 0x50CA + i for i, c in enumerate('ABCDEFGHIJKLMNOP*RSTUVWXYZ-?')}
    cod.update({str(i): 0x50C0 + i for i in range(10)})
    cod.update({' ': 0xBF, '~': 0x50EC, '^': 0x50ED})
    B = 0x33B830 - 0xC0 * 32
    acento = {'~': (0xCA, ['..FF.F3.', '.F3FF3..']), '^': (0xD8, ['..FFF3..', '.F3.3F3.'])}
    for c, (letra, topo) in acento.items():
        k = cod[c] & 0x3FF
        assert not any(ROM[B + 0xEA * 32 + 1:B + 0xEA * 32 + 1])
        t = tile(B, letra)
        n = [[0] * 8 for _ in range(8)]
        poe(n, topo, 0, 0)
        n[2:] = [t[0], t[2], t[3], t[4], t[6], t[7]]
        tiles('roleta', n, {(0, 0): (B + k * 32, k)})
    textos, _ = abre_mapa(0x3BB9FC)
    novo = textos[:]
    for lin, velho, frase in ((8, ' PRESS BUTTON ', 'APERTE O BOT~O'), (9, 'PLAYER BET*1UP', 'SUA APOSTA*1UP'),
                              (10, 'PLAYER BET*2UP', 'SUA APOSTA*2UP'), (11, 'PLAYER BET*3UP', 'SUA APOSTA*3UP'),
                              (12, 'PLAYER BET*5UP', 'SUA APOSTA*5UP'), (13, '3 COINS SERVICE', 'B^NUS 3 MOEDAS '),
                              (15, 'NO  BONUS', 'SEM B^NUS'), (16, 'PLAYER    UP', 'GANHOU    UP')):
        x = {8: 8, 13: 7, 15: 10}.get(lin, 8)
        assert textos[lin * 32 + x:lin * 32 + x + len(velho)] == [cod[c] for c in velho], frase
        assert len(frase) == len(velho)
        novo[lin * 32 + x:lin * 32 + x + len(frase)] = [cod[c] for c in frase]
    grava_mapa('roleta', 0x3BB9FC, novo, 0x02002C94, (8, 9, 10, 11, 12, 13, 15, 16))

    # placa BET (quatro cores) e CHERRY
    A3 = {'A': ['111', '1.1', '111', '1.1', '1.1'], 'P': ['111', '1.1', '111', '1..', '1..'], 'O': ['111', '1.1', '1.1', '1.1', '111'],
          'S': ['111', '1..', '111', '..1', '111'], 'T': ['111', '.1.', '.1.', '.1.', '.1.']}
    for i in range(4):
        k = 0xF0 + i * 4
        m = tela(B, [G.R(k, 4)])
        for y in range(1, 8):
            for x in range(4, 28):
                if m[y][x] == 1 or 6 <= x < 26:
                    m[y][x] = 15
        poe(m, monta(A3, 'APOSTA', 1), 4, 2)
        tiles('roleta', m, {(c, 0): (B + (k + c) * 32, k + c) for c in range(4)})
    C4 = {'C': ['.111', '11..', '11..', '11..', '11..', '.111'], 'E': ['1111', '11..', '111.', '11..', '11..', '1111'],
          'R': ['1111.', '1...1', '1...1', '1111.', '1..1.', '1...1'], 'J': ['..1', '..1', '..1', '..1', '1.1', '.1.'],
          'A': ['.11.', '1..1', '1..1', '1111', '1..1', '1..1']}
    B = 0x2FBE24
    m = tela(B, [G.R(0x10, 4), G.R(0x14, 4)])
    for y in range(2, 10):
        m[y][1:31] = [2] * 30
    poe(m, monta(C4, 'CEREJA', 1), 1, 3)
    tiles('roleta', m, {(c, l): (B + (0x10 + l * 4 + c) * 32, 0x810 + l * 4 + c) for c in range(4) for l in range(2)})

    # -------------------------------------------------------------- YOSHI CHALLENGE -> DESAFIO YOSHI
    B = 0x32129C
    L = [G.R(l * 16, 16) + G.R(0x40 + l * 16, 14) for l in range(4)]
    m = tela(B, L)

    def letra(a, b):
        return [[m[y][x] for x in range(a, b)] for y in range(32)]
    onde = {'O': (20, 37), 'S': (37, 54), 'H': (54, 73), 'I': (73, 81), 'E': (170, 185), 'A': (121, 140), 'Y': (5, 20)}
    let = {c: letra(*v) for c, v in onde.items()}
    # F: o E sem a barra de baixo (haste do I); D: haste do E e metade direita do O
    let['F'] = [l if y < 20 else let['I'][y] + [15] * 7 for y, l in enumerate(let['E'])]
    let['D'] = [let['E'][y][:6] + let['O'][y][6:] for y in range(32)]
    n = [[15 if p else 0 for p in l] for l in m]
    frase = 'DESAFIO YOSHI'
    larg = sum(len(let[c][0]) if c != ' ' else 9 for c in frase)
    x = (240 - larg) // 2
    print('DESAFIO YOSHI', larg)
    for c in frase:
        if c == ' ':
            x += 9
            continue
        g = let[c]
        for y in range(32):
            for i, p in enumerate(g[y]):
                if p not in (0, 15) and 0 <= x + i < 240:
                    n[y][x + i] = p
        x += len(g[0])
    tiles('desafio do Yoshi', n, {(c, l): (B + k * 32, k) for l, li in enumerate(L) for c, k in enumerate(li)})

    # PRESS START -> APERTE START (seis letras estreitas em cinco sprites)
    B = 0x322A9C
    Y5 = {'A': ['.111.', '11.11', '11.11', '11111', '11.11', '11.11'], 'P': ['1111.', '11.11', '11.11', '1111.', '11...', '11...'],
          'E': ['1111', '11..', '111.', '11..', '11..', '1111'], 'R': ['1111.', '11.11', '11.11', '1111.', '11.11', '11.11'],
          'T': ['1111', '.11.', '.11.', '.11.', '.11.', '.11.']}
    m = vazia(5, 1)
    g = monta(Y5, 'APERTE', 1)
    assert len(g[0]) <= 38
    poe(m, g, 1, 1)
    m = contorno(m, (1,), 5)
    novos = [0xDE, 0xDF, 0xF8, 0xF9, 0xFA]
    assert not any(any(ROM[B + k * 32:B + k * 32 + 32]) for k in novos)
    tiles('desafio do Yoshi', m, {(i, 0): (B + k * 32, 0x800 + k) for i, k in enumerate(novos)})
    for i, k in enumerate(novos):
        assert le16(0x343968 + i * 8, 2) == [i * 8, 0]
        meias('desafio do Yoshi', 0x343968 + i * 8 + 4, [k])

    # -------------------------------------------------------------- Mario Bros. Classic
    MB = 'Mario Bros.'
    FOLHA = 0xE353C                              # desenhos comprimidos (Huffman)
    velha, tam = abre(ROM, FOLHA)
    nova = bytearray(velha)
    XIS = velha[0x2F9 * 32:0x2FA * 32]

    def lem(k):
        return [[(velha[k * 32 + y * 4 + (x >> 1)] >> ((x & 1) * 4)) & 15 for x in range(8)] for y in range(8)]

    def poem(m, onde):
        for (c, l), k in onde.items():
            nova[k * 32:k * 32 + 32] = bytes_do(m, c * 8, l * 8)

    def livre(*ks):
        for k in ks:
            assert velha[k * 32:k * 32 + 32] == XIS, hex(k)

    # GAME OVER -> FIM DE JOGO (64 x 16, letra inclinada)
    J = {'F': ['1111', '11..', '11..', '11..', '11..', '111.', '11..', '11..', '11..', '11..', '11..', '11..'],
         'I': ['11'] * 12, 'M': ['11..11', '111111', '111111', '11..11'] + ['11..11'] * 8,
         'D': ['1111.'] + ['11.11'] * 10 + ['1111.'],
         'E': ['1111', '11..', '11..', '11..', '11..', '111.', '11..', '11..', '11..', '11..', '11..', '1111'],
         'J': ['..11'] * 9 + ['1.11', '1.11', '.11.'], 'O': ['.111.'] + ['11.11'] * 10 + ['.111.'],
         'G': ['.111.', '11.11', '11...', '11...', '11...', '11...', '11111', '11.11', '11.11', '11.11', '11.11', '.111.'], ' ': ['..'] * 12}
    m = vazia(8, 2)
    for x0, frase in ((0, 'FIM DE'), (32, 'JOGO')):   # o jogo separa as metades por 8 pixels
        g = monta(J, frase, 1)
        assert len(g[0]) <= 29, frase
        for y, l in enumerate(g):
            for x, p in enumerate(l):
                if p == '1':
                    m[y + 2][x0 + x + 1 + min((11 - y) // 5, 30 - len(g[0]))] = 1
    m = contorno(m, (1,), 3)
    for y in range(9, 16):                       # claro em cima, rosa embaixo
        m[y] = [6 if p == 1 else p for p in m[y]]
    livre(0x2FA, 0x31A, 0x2FB, 0x31B, 0x2FC, 0x31C, 0x2FD, 0x31D)
    cel = [0x2F0, 0x2F1, 0x2F2, 0x2F3, 0x2F4, 0x2F5, 0x2FA, 0x2FB]
    poem(m, {(i, l): k + l * 32 for i, k in enumerate(cel) for l in range(2)})
    assert le16(0xB93D8, 4) == [0x2F4, 0x2F5, 0x2F3, 0x2A5]
    meias(MB, 0xB93D8, cel[4:])

    # CLEAR!! -> VENCEU! (sete letras inclinadas; N e U novas, no mesmo estilo)
    # O CLEAR pegava E e A do GAME OVER, que agora diz FIM DE JOGO: V e E ganham copias proprias.
    NU = {'N': ['..7...7.', '.717.717', '.151.151', '.1441141', '.1441141', '.1445141', '71414141', '1414451.',
                '1411441.', '1411441.', '141.141.', '131.131.', '131.131.', '131.131.', '7117717.', '.77..7..'],
          'U': ['..77..7.', '.7117717', '.1451141', '.1451141', '.1541141', '71441141', '14511417', '1451141.',
                '1541141.', '1441141.', '1441441.', '1331331.', '1333331.', '7133317.', '.711117.', '..7777..']}
    livre(*(k + l * 32 for k in range(0x33C, 0x340) for l in range(2)))
    for de, k in ((0x2F5, 0x33E), (0x2F3, 0x33F)):
        poem(lem(de) + lem(de + 32), {(0, 0): k, (0, 1): k + 32})
    for c, k in (('N', 0x33C), ('U', 0x33D)):
        m = [[int(p) if p != '.' else 0 for p in l] for l in NU[c]]
        poem(m, {(0, 0): k, (0, 1): k + 32})
    assert le16(0xDC5B4, 14) == [0x273, 0x274, 0x2F3, 0x2F1, 0x2A5, 0x27D, 0x27D, 0, 8, 8, 8, 9, 10, 5]
    meias(MB, 0xDC5B4, [0x33E, 0x33F, 0x33C, 0x273, 0x33F, 0x33D, 0x27D, 0, 8, 8, 8, 8, 8, 10])

    # GAME OVER grande, depois de responder NAO (duas metades de 64 x 16)
    cheio = ['..#######..', '.#########.', '###########']
    K = {'F': ['#########'] * 3 + ['####.....'] * 2 + ['########.'] * 3 + ['####.....'] * 4, 'I': ['####'] * 12,
         'M': ['####....####', '#####..#####', '############', '############', '####.##.####', '####.##.####'] + ['####....####'] * 6,
         'D': ['########..', '#########.', '##########'] + ['####..####'] * 6 + ['##########', '#########.', '########..'],
         'E': ['#########'] * 3 + ['####.....'] * 2 + ['########.'] * 2 + ['####.....'] * 2 + ['#########'] * 3,
         'J': ['......####'] * 7 + ['####..####'] * 2 + ['##########', '.########.', '..######..'],
         'O': cheio + ['####...####'] * 6 + cheio[::-1],
         'G': cheio + ['####.......'] * 2 + ['####..#####'] * 2 + ['####...####'] * 2 + cheio[::-1], ' ': ['..'] * 12}
    for frase, k, x0 in (('FIM DE', 0x2E0, 2), ('JOGO', 0x2E8, 2)):
        m = vazia(8, 2)
        g = monta(K, frase, 2)
        assert x0 + len(g[0]) + 4 < 64, (frase, len(g[0]))
        for y, l in enumerate(g):
            for x, p in enumerate(l):
                if p == '#':
                    m[y + 2][x0 + x + (11 - y) // 3] = 7 if y == 11 else 6 if y == 10 else 4
        m = contorno(m, (4, 6, 7), 3)
        m = [[p or q for p, q in zip(*l)] for l in zip(m, contorno(m, (3,), 9))]
        poem(m, {(i, l): k + i + l * 32 for i in range(8) for l in range(2)})

    # CONTINUE? YES NO CREDIT -> CONTINUA? SIM NAO FICHAS (fundo de cor A)
    F8 = {'A': ['..1111..', '.11..11.', '.11..11.', '.111111.', '.11..11.', '.11..11.'],
          'M': ['.11..11.', '.111111.', '.111111.', '.1.11.1.', '.1....1.', '.1....1.'],
          'F': ['.111111.', '.11.....', '.11111..', '.11.....', '.11.....', '.11.....'],
          'H': ['.11..11.', '.11..11.', '.111111.', '.11..11.', '.11..11.', '.11..11.'],
          }

    def letra8(g):
        t = [[0] * 8 for _ in range(8)]
        poe(t, g, 0, 1, 15)
        for y in range(8):                       # borda esquerda clara, como nas outras letras
            for x in range(8):
                if t[y][x] == 15 and (x == 0 or not t[y][x - 1]):
                    t[y][x] = 14
        t = contorno(t, (14, 15), 2)
        return [[p or 10 for p in l] for l in t]
    til = vazia(2, 1, 10)                        # NAO cabe em dois sprites, com o til
    N4 = {'N': ['1..1', '11.1', '1.11', '1..1', '1..1'], 'A': ['.11.', '1..1', '1111', '1..1', '1..1'], 'O': ['.11.', '1..1', '1..1', '1..1', '.11.']}
    poe(til, monta(N4, 'NAO', 1), 1, 3, 15)
    poe(til, ['.1.1', '1.1.'], 6, 0, 15)
    til = [[p or 10 for p in l] for l in contorno([[0 if p == 10 else p for p in l] for l in til], (15,), 2)]
    onde8 = {'A': 0x2FE, 'M': 0x2FF, 'F': 0x31E, 'H': 0x31F, '1': 0x33A, '2': 0x33B}
    livre(*onde8.values())
    for c, k in onde8.items():
        poem(letra8(F8[c]) if c in F8 else til, {(0 if c != '2' else 1, 0): k})
    cod = dict(zip('CONTIUEYSRD', [0x365, 0x366, 0x367, 0x368, 0x369, 0x36A, 0x36B, 0x36C, 0x36D, 0x36E, 0x36F]))
    cod['?'] = 0x288
    novo_cod = {**cod, **onde8}
    for em, velho, frase in ((0xB93E0, 'CONTINUE?', 'CONTINUA?'), (0xB93F2, 'YES', 'SIM'), (0xB93F8, 'NO', '12'),
                             (0xB93FC, 'CREDIT', 'FICHAS')):
        assert le16(em, len(velho)) == [cod[c] for c in velho]
        meias(MB, em, [novo_cod[c] for c in frase])

    # PHASE -> FASE (o primeiro sprite fica vazio)
    a = lem(0x32E) + lem(0x34E)                  # E
    f = [l[:] for l in a]
    f[10] = [2, 8, 8, 2, 2, 2, 2, 0]
    for y, p in ((11, 8), (12, 8), (13, 9), (14, 9), (15, 2)):
        f[y] = [2, p, p, 2, 0, 0, 0, 0]
    poem(f, {(0, 0): 0x2FC, (0, 1): 0x31C})
    poem(vazia(1, 2), {(0, 0): 0x2FD, (0, 1): 0x31D})
    assert le16(0xB9B18, 5) == [0x32A, 0x32B, 0x32C, 0x32D, 0x32E]
    meias(MB, 0xB9B18, [0x2FD, 0x2FC, 0x32C, 0x32D, 0x32E])

    # painel BONUS GAME -> FASE BONUS (pontos de luz)
    m = [[p for c in range(14) for p in lem(0x380 + l * 32 + c)[y]] for l in range(4) for y in range(8)]
    acesos = {(x, y) for y in range(8, 24) for x in range(4, 107) if m[y][x] == 15}
    col = sorted({x for x, _ in acesos})
    letras, ini = [], col[0]
    for a, b in zip(col, col[1:] + [999]):       # separa as letras do painel original
        if b - a > 2:
            letras.append({(x - ini // 2 * 2, y) for x, y in acesos if ini <= x <= a})
            ini = b
    print('painel', len(letras), [max(x for x, _ in l) + 1 for l in letras])
    assert len(letras) == 9
    let = dict(zip('BONUSGAME', letras))
    let['F'] = {(x, y) for x, y in let['E'] if y < 17 or x < 4}
    for y in range(8, 24):
        for x in range(4, 107):
            m[y][x] = (11 if x % 2 == 0 else 2) if y % 2 else (12 if x % 2 == 0 else 11)
    larg = {c: (max(x for x, _ in l) + 4) // 2 * 2 for c, l in let.items()}
    frase = 'FASE BONUS'
    x0 = (112 - sum(larg.get(c, 6) for c in frase)) // 4 * 2
    for n, c in enumerate(frase):
        for x, y in let.get(c, ()):
            m[y][x0 + x] = 15
        if c == 'O':
            meio = x0 + larg[c] // 2 // 2 * 2 - 2
            for x, y in ((0, 7), (1, 6 + 1), (2, 6), (3, 7), (4, 7)):
                if (x + y) % 2 == 0:
                    m[y][meio + x] = 15
        x0 += larg.get(c, 6)
    poem(m, {(c, l): 0x380 + l * 32 + c for c in range(14) for l in range(4)})

    # o mesmo espaco comprimido: os quadradinhos vazios que sobram viram cor lisa
    for k in range(0x400):
        if nova[k * 32:k * 32 + 32] == XIS:
            nova[k * 32:k * 32 + 32] = bytes(32)
    comp = fecha(ROM, FOLHA, bytes(nova))
    print('folha do Mario Bros.', len(comp), 'de', tam)
    assert len(comp) <= tam
    comp += ROM[FOLHA + len(comp):FOLHA + tam]
    dados(MB, FOLHA, comp)
    for k in range(0x400):
        a, b = velha[k * 32:k * 32 + 32], bytes(nova[k * 32:k * 32 + 32])
        if a != b and (a != XIS or any(b) or k in (0x2FD, 0x31D)):
            so_ram(MB, 0x06010000 + k * 32, a, b)

    # pausa do Mario Bros. (as letras existem tambem na folha da batalha)
    p8 = dict(zip('COTINUERV', [0x20D, 0x20E, 0x20F, 0x210, 0x211, 0x212, 0x213, 0x214, 0x215]))
    p8.update({'S': 0x1ED, 'A': 0x1EE})
    assert le16(0xB99BA, 8) == [p8[c] for c in 'CONTINUE']
    meias(MB, 0xB99BA, [p8[c] for c in 'CONTINUA'])
    assert le16(0xB99DA, 5) == [0x1BA, 0x1BB, 0x212, 0x210, 0x20F] and le16(0xB99E4, 5) == [0x54, 0x5C, 0x64, 0x68, 0x70]
    meias(MB, 0xB99DA, [p8[c] for c in 'SAIRR'])
    meias(MB, 0xB99E4, [0x5A, 0x62, 0x66, 0x6E, 0x6E])

    # resultado da fase bonus: PERFECT!! -> PERFEITO, NO BONUS -> SEM BONUS
    B = 0x370E00
    let = {c: 0x121 + i for i, c in enumerate('ABCDEFGHIJKLMNOPQRSTUVWXYZ')}
    assert le16(0xB94E0, 8) == [0x6000 | let[c] for c in 'PERFECT'] + [0x611B]
    meias(MB, 0xB94E0, [0x6000 | let[c] for c in 'PERFEITO'])
    assert le16(0xB94F0, 8) == [0x5000 | (let[c] if c != ' ' else 0x159) for c in 'NO BONUS']
    m = vazia(8, 1)
    x = 0
    for c in 'SEM BON':
        if c == ' ':
            x += 5
            continue
        for y, l in enumerate(tile(B, let[c])):
            for i, p in enumerate(l):
                if p and (not m[y][x + i] or p not in (7,)):
                    m[y][x + i] = p
        x += 7
    # letras J K Q W Y Z: nenhuma frase do jogo usa (a fonte e a mesma da batalha)
    novos = [let[c] for c in 'JKQWYZ']
    assert not any(p for l in m for p in l[48:])
    tiles(MB + ' (bonus)', m, {(i, 0): (B + k * 32, k) for i, k in enumerate(novos)})
    meias(MB + ' (bonus)', 0xB94F0, [0x5000 | k for k in novos] + [0x5000 | let['U'], 0x5000 | let['S']])
