"""Procura estalos: saltos bruscos entre amostras, fora do padrao do trecho em volta, e buracos de silencio.
py estalos.py a.wav [b.wav ...]"""
import array, math, os, sys, wave
from concurrent.futures import ProcessPoolExecutor


def mede(f):
    w = wave.open(f); r = w.getframerate(); s = array.array('h', w.readframes(w.getnframes()))
    m = [a + b for a, b in zip(s[::2], s[1::2])]                      # soma dos dois lados
    n = r // 100; pico = []; base = []; e = []; degrau = 0
    for i in range(0, len(m) - n - 2, n):                             # blocos de 10 ms
        b = m[i:i + n + 2]; d1 = [y - x for x, y in zip(b, b[1:])]; d2 = [y - x for x, y in zip(d1, d1[1:])]
        pico.append(max(map(abs, d2))); base.append(math.sqrt(sum(x * x for x in d2) / len(d2)) + 60)
        e.append(math.sqrt(sum(x * x for x in b) / len(b))); degrau = max(degrau, max(map(abs, d1)))
    est = []
    for i, p in enumerate(pico):                                      # um degrau isolado aparece como pico na curvatura
        v = sorted(base[max(0, i - 5):i + 6])
        if p > 3000 and p > 25 * v[len(v) // 2]: est.append(i / 100)
    bur = [i / 100 for i in range(2, len(e) - 2) if e[i] < 4 and min(e[i - 2:i]) > 600 and max(e[i + 1:i + 3]) > 600]
    sat = sum(abs(x) >= 32767 for x in s)
    return '%-44s %.1f s rms=%.0f saturadas=%d degrau max=%.0f estalos=%d %s buracos=%d' % (
        '/'.join(f.replace('\\', '/').split('/')[-3:]), len(m) / r, math.sqrt(sum(x * x for x in m) / max(1, len(m))) / 2, sat, degrau / 2, len(est), est[:6], len(bur))


if __name__ == '__main__':
    with ProcessPoolExecutor(min(6, os.cpu_count())) as ex:
        for l in ex.map(mede, sys.argv[1:]): print(l, flush=True)
