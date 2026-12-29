"""Huffman do BIOS do GBA (8 bits). A volta usa a mesma arvore do original."""
import struct


def arvore(d, o):
    """{bits: valor} lendo a arvore que comeca em o + 4."""
    cod, pilha, vistos = {}, [(o + 5, '')], {o + 5}
    while pilha:
        no, bits = pilha.pop()
        v = d[no]
        filho = o + 4 + ((no - o - 4) & ~1) + ((v & 63) + 1) * 2
        for b in (0, 1):
            if v & (0x40 if b else 0x80):
                cod[bits + str(b)] = d[filho + b]
            elif len(bits) < 24 and filho + b not in vistos:   # ha nos mortos que voltam ao comeco
                vistos.add(filho + b)
                pilha.append((filho + b, bits + str(b)))
    return cod


def abre(d, o):
    """Devolve (bytes, tamanho comprimido)."""
    h = struct.unpack_from('<I', d, o)[0]
    assert h & 0xFF == 0x28
    de = arvore(d, o)
    p = o + 4 + (d[o + 4] + 1) * 2
    r, bits = bytearray(), ''
    while len(r) < h >> 8:
        for c in format(struct.unpack_from('<I', d, p)[0], '032b'):
            bits += c
            if bits in de:
                r.append(de[bits])
                bits = ''
                if len(r) == h >> 8:
                    break
        p += 4
    return bytes(r), p - o


def fecha(d, o, novo):
    cod = {}
    for b, k in arvore(d, o).items():
        if k not in cod or len(cod[k]) > len(b):
            cod[k] = b
    faltam = set(novo) - set(cod)
    assert not faltam, ('fora da arvore', sorted(map(hex, faltam)))
    bits = ''.join(cod[b] for b in novo)
    bits += '0' * (-len(bits) % 32)
    corpo = b''.join(struct.pack('<I', int(bits[i:i + 32], 2)) for i in range(0, len(bits), 32))
    fim = o + 4 + (d[o + 4] + 1) * 2
    return d[o:fim] + corpo
