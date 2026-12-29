"""Prova local do modo em rede: abre N copias do jogo neste PC e as liga pela rede.

  py prova.py jogar                      duas janelas no ritmo normal, para jogar a mao
  py prova.py roteiro NOME --quadros N   roteiro de botoes roteiros/NOME.txt, sem ninguem jogar
      linhas do roteiro: quadro  botoes_J1  botoes_J2 [J3 J4]   (ex.: 600 START -)
      --de NOME       continua do ponto salvo por outra prova
      --ritmo         no ritmo normal de 60 fps (padrao: o mais rapido possivel)
      --atraso        sincronia por atraso (padrao: rollback)

  --jogadores N   2 a 4; com 3 ou 4 o jogador 1 repassa os pacotes dos outros
  --wan A,J,P     internet simulada entre cada convidado e o jogador 1: A ms por sentido, J ms de
                  oscilacao e P por cento de pacotes perdidos (ex.: 40,10,2 = ping perto de 80 ms). Use com --ritmo
  --ataque T      estranho (inunda todos), corromper (rede que estraga pacotes), repetir (quem esta no caminho
                  reenvia pacotes antigos nos dois sentidos), puro (quem esta no caminho poe na conversa pacotes
                  sem criptografia, com soma certa: tchau, novo atraso, botoes...) ou intruso (copia pacotes reais da
                  partida e os reenvia de outro endereco e de outra porta, para tomar um lugar ou falar pelo jogador 1)
  --exe E         executavel (padrao: build)
  --modos M       original ou mod, para o pacote que prepara o jogo no PC; com virgula, um por jogador
  --idiomas pt,en idioma de cada jogador; --som grava som.wav de cada lado; --som-original desliga o som melhorado

Tudo fica em build/provas (ou na pasta da variavel PROVAS). Nunca usa os saves do jogador.
"""
import argparse, os, random, re, shutil, socket, subprocess, sys, tomllib
from pathlib import Path
A = Path(__file__).resolve().parent
JG = A.parent.parent
sys.path.insert(0, str(A.parent)); import ambiente
ROM, BIOS = ambiente.rom(), ambiente.bios()
PROVAS = Path(os.environ.get('PROVAS') or ambiente.BUILD / 'provas')
BIT = dict(A=1, B=2, SELECT=4, START=8, RIGHT=16, LEFT=32, UP=64, DOWN=128, R=256, L=512)


def botoes(s):
    return 0 if s == '-' else sum(BIT[x] for x in s.split('+'))


def portas(n):
    s = [socket.socket(socket.AF_INET, socket.SOCK_DGRAM) for _ in range(n)]
    for x in s: x.bind(('127.0.0.1', 0))
    r = [x.getsockname()[1] for x in s]
    for x in s: x.close()
    return r


def soma(b):
    h = 2166136261
    for x in b: h = ((h ^ x) * 16777619) & 0xffffffff
    return h


def estranho(pt, sessao, conta, fim):
    import struct, time
    r = random.Random(1); s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); s.bind(('127.0.0.2', 0))
    while not fim.is_set():
        for k in range(20):
            c = struct.pack('<IHI', 0x524E4554, r.randrange(48), sessao) + r.randbytes(r.randrange(4, 90))
            m = [c + struct.pack('<I', soma(c)), r.randbytes(1400), r.randbytes(60), b''][k % 4]
            for d in pt: s.sendto(m, ('127.0.0.1', d)); conta[0] += 1
        time.sleep(.002)


def caminho(tipo, wan, pt, meio, conta, fim, sessao):
    """Entre cada convidado i e o jogador 1: o convidado fala com meio[i]; o jogador 1 ve meio[n + i]."""
    import heapq, select, struct, time
    r = random.Random(1); n = len(pt); fila = []; ordem = 0; s = {}
    at, osc, perda = wan or (0, 0, 0)
    for i in range(1, n):
        for lado in (0, 1):
            x = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); x.bind(('127.0.0.1', meio[lado * n + i])); x.setblocking(False); s[x] = (i, lado)
    par = {v: k for k, v in s.items()}
    fora, velhos = [], []
    for ip in ('127.0.0.2', '127.0.0.1'):
        x = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); x.bind((ip, 0)); fora.append(x)
    t0 = time.perf_counter()
    while not fim.is_set():
        agora = time.perf_counter()
        while fila and fila[0][0] <= agora:
            _, _, sk, d, para = heapq.heappop(fila)
            try: sk.sendto(d, para)
            except OSError: pass
        for x in select.select(list(s), [], [], .001 if fila else .02)[0]:
            i, lado = s[x]                       # lado 0: veio do convidado i; lado 1: veio do jogador 1
            try: m = bytearray(x.recvfrom(4096)[0])
            except OSError: continue
            conta[1] += 1
            if perda and r.random() * 100 < perda: continue
            sk, para = (par[i, 1], ('127.0.0.1', pt[0])) if lado == 0 else (par[i, 0], ('127.0.0.1', pt[i]))
            pronto = agora - t0 > 4 and len(m) > 15
            if tipo == 'corromper' and pronto and r.random() < .10:
                conta[0] += 1
                for _ in range(r.randrange(1, 5)): m[r.randrange(len(m))] ^= 1 << r.randrange(8)
                if r.random() < .3: m = m[:r.randrange(len(m))]
            if tipo == 'repetir':
                velhos.append((sk, para, bytes(m)))
                if len(velhos) > 6000: velhos[r.randrange(3000)] = velhos.pop()
                for vs, vp, vm in r.choices(velhos, k=4): vs.sendto(vm, vp); conta[0] += 1
            if tipo == 'puro':
                for _ in range(3):
                    c = struct.pack('<IHIB', 0x524E4554, r.randrange(48), sessao, r.randrange(n)) + r.randbytes(r.randrange(0, 60))
                    sk.sendto(c + struct.pack('<I', soma(c)), para); conta[0] += 1
            if tipo == 'intruso' and len(m) > 15:    # desde o primeiro pacote: disputa o lugar na entrada
                for f in fora:
                    c = bytearray(m)
                    for _ in range(r.randrange(0, 4)): c[r.randrange(10, len(c) - 4)] = r.randrange(256)
                    c[-4:] = struct.pack('<I', soma(c[:-4]))
                    for d in pt: f.sendto(c, ('127.0.0.1', d)); conta[0] += 1
            if wan:
                ordem += 1; heapq.heappush(fila, (agora + max(0, r.gauss(at, osc / 2)) / 1000, ordem, sk, bytes(m), para))
            else:
                try: sk.sendto(m, para)
                except OSError: pass


def tempos(csvs, quadros):
    """Tabela por console: ritmo real, trabalho por quadro novo (com o que foi refeito) e maior espera."""
    import csv
    pct = lambda v, p: sorted(v)[min(len(v) - 1, int(p * len(v)))]
    for nome, f in csvs:
        L = [{k: float(v) for k, v in l.items()} for l in csv.DictReader(open(f))][60:max(61, quadros - 60)]
        q = [l['t_ms'] for l in L]; iv = [b - a for a, b in zip(q, q[1:])]; w = [l['trabalho_ms'] + l['imagem_ms'] for l in L]
        print('TEMPOS %-10s fps=%.2f media=%.2f p99=%.2f pico=%.1f | intervalo p99=%.1f max=%.1f >25ms=%d >50ms=%d | refeitos=%d (max %d) atraso=%d-%d' % (
            nome, 1000 * len(iv) / (q[-1] - q[0]), sum(w) / len(w), pct(w, .99), max(w), pct(iv, .99), max(iv), sum(x > 25 for x in iv), sum(x > 50 for x in iv),
            sum(l['refeitos'] for l in L), max(l['refeitos'] for l in L), min(l['atraso'] for l in L), max(l['atraso'] for l in L)))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('modo', choices=['jogar', 'roteiro']); p.add_argument('nome', nargs='?', default='jogar')
    p.add_argument('--quadros', type=int, default=0); p.add_argument('--jogadores', type=int, default=2)
    p.add_argument('--de'); p.add_argument('--ritmo', action='store_true'); p.add_argument('--atraso', action='store_true')
    p.add_argument('--delay', type=int, default=3); p.add_argument('--fotos', type=int, default=0)
    p.add_argument('--ataque', choices=['estranho', 'corromper', 'repetir', 'puro', 'intruso']); p.add_argument('--wan'); p.add_argument('--previsao', type=int, default=0); p.add_argument('--saida'); p.add_argument('--mostrar', action='store_true'); p.add_argument('--errar', action='store_true')
    p.add_argument('--exe', default=str(ambiente.exe())); p.add_argument('--modos', default='mod')
    p.add_argument('--idiomas', default='pt,pt,pt,pt'); p.add_argument('--som', action='store_true'); p.add_argument('--som-original', action='store_true')
    p.add_argument('--fraco', help='J1 no PC fraco simulado: "--cpus 4" (N100) ou "--cpus 2 --roubo 50" (N4500); J2 fica nos outros nucleos')
    a = p.parse_args(); n = a.jogadores
    d = PROVAS / (a.saida or a.nome)
    if a.modo == 'roteiro': shutil.rmtree(d, ignore_errors=True)
    d.mkdir(parents=True, exist_ok=True)
    linhas = []
    if a.modo == 'roteiro':
        for l in (A / 'roteiros' / (a.nome + '.txt')).read_text().splitlines():
            l = l.split('#')[0].split()
            if l: linhas.append((int(l[0]), [botoes(x) for x in (l[1:] + ['-'] * 4)[:n]]))
    pt, sessao, ps, chave = portas(n), random.randrange(1, 2**31), [], os.urandom(32).hex()   # como a sala: nova a cada partida
    wan = [float(x) for x in a.wan.split(',')] if a.wan else None
    meio = portas(2 * n) if wan or a.ataque in ('corromper', 'repetir', 'puro', 'intruso') else None
    import threading
    conta, fim = [0, 0], threading.Event()
    if a.ataque == 'estranho': threading.Thread(target=estranho, args=(pt, sessao, conta, fim), daemon=True).start()
    if meio: threading.Thread(target=caminho, args=(a.ataque, wan, pt, meio, conta, fim, sessao), daemon=True).start()
    for i in range(n):
        j = d / ('j%d' % (i + 1)); j.mkdir(exist_ok=True)
        exe = ambiente.pasta_de_jogo(a.exe, j, a.modos.split(',')[i % len(a.modos.split(','))])       # mesmos arquivos, sem gastar disco
        (j / 'rom.cfg').write_text(ROM.as_posix() + '\n')
        cmd = [str(exe), '--rom', str(ROM), '--bios', str(BIOS), '--save', str(j / 'teste.sav'), '--scale', '3',
               '--netplay-seat', str(i), '--netplay-session', str(sessao), '--netplay-players', str(n),
               '--netplay-delay', str(a.delay), '--netplay-bind', '127.0.0.1:%d' % pt[i],
               '--netplay-checkpoint', str(j / 'ponto.paired'), '--netplay-delay-sync' if a.atraso else '--netplay-rollback']
        if a.previsao: cmd += ['--netplay-prediction', str(a.previsao)]
        if i: cmd += ['--netplay-peer', '127.0.0.1:%d' % (meio[i] if meio else pt[0])]      # como no launcher: a sala
        elif n == 2: cmd += ['--netplay-peer', '127.0.0.1:0']                                 # ja diz de onde vem cada um
        if not i: cmd += ['--netplay-guests', ','.join('127.0.0.1:%d' % (meio[n + k] if meio else pt[k]) for k in range(1, n))]
        amb = {k: v for k, v in os.environ.items() if not k.startswith(('GBARECOMP_', 'GBA_RB_', 'NETTEST_')) or k in ('NETTEST_ESPELHO', 'GBARECOMP_DISCORD_PIPE')}
        amb['GBARECOMP_NETPLAY_KEY'] = chave
        if not (Path(a.exe).parent / 'libstdc++-6.dll').is_file(): amb = ambiente.com_compilador(amb)
        amb['SMA_TRADUCAO'] = '1' if a.idiomas.split(',')[i] == 'pt' else '0'
        (j / 'traducao.ini').write_text('ligada = ' + amb['SMA_TRADUCAO'] + '\n')
        if a.som_original: amb['GBARECOMP_AUDIO_SHADOW'] = '0'
        if a.som: amb['NETTEST_SOM'] = str(j / 'som.wav')
        if a.modo == 'roteiro':
            (j / 'botoes.txt').write_text(''.join('%d %d\n' % (t, k[i]) for t, k in linhas))
            cmd += ['--frames', str(a.quadros), '--volume', '0']
            amb['NETTEST_INPUTS'] = str(j / 'botoes.txt')
            if not a.mostrar: amb.update(GBARECOMP_WINDOW_HIDDEN='1', SDL_AUDIODRIVER='dummy')
            amb['GBARECOMP_VSYNC'] = '0'; amb['NETTEST_ESTADO'] = str(j / 'ponto.estado')
            if not a.ritmo: amb['NETTEST_UNCAPPED'] = '1'
            else: amb['NETTEST_CSV'] = str(j / 'quadros.csv')
            if a.fotos: amb.update(NETTEST_CAPTURE=str(j / 'foto-'), NETTEST_EVERY=str(a.fotos))
            if a.errar and i == 0: amb['GBA_RB_FORCE_MISPREDICT'] = '7'
            if a.errar or a.som: amb['NETTEST_TICKS'] = str(j / 'ticks.txt')
            if a.de: cmd += ['--netplay-resume', str(PROVAS / a.de / ('j%d' % (i + 1)) / 'ponto.paired')]
        if a.fraco and i == 0: cmd = [str(ambiente.valor('PC_FRACO')), *a.fraco.split(), '--'] + cmd
        ps.append(subprocess.Popen(cmd, cwd=j, env=amb, stdout=open(j / 'log.txt', 'w'), stderr=subprocess.STDOUT))
    if a.fraco:
        import ctypes
        for q in ps[1:]: ctypes.windll.kernel32.SetProcessAffinityMask(ctypes.c_void_p(int(q._handle)), ctypes.c_size_t(0xF))
    if a.modo == 'jogar':
        print('Duas janelas abertas. Feche-as para terminar.')
    ok = True
    for i, q in enumerate(ps):
        try: r = q.wait(None if a.modo == 'jogar' else 60 + a.quadros // 15)
        except subprocess.TimeoutExpired: q.kill(); r = 'tempo esgotado'
        ok &= r == 0
        t = (d / ('j%d/log.txt' % (i + 1))).read_text(errors='replace')
        print('J%d saiu com %s' % (i + 1, r))
        if r: print(t[-2500:])
        else: print('\n'.join(l for l in t.splitlines() if re.search(r'NETTEST|MP2K|traducao|GBA-STAGES|agreed|replay=|miss|interp|coverage', l, re.I)))
    fim.set()
    if a.ataque: print('ATAQUE %s: %d pacotes' % (a.ataque, conta[0]))
    if a.wan: print('INTERNET SIMULADA %s: %d pacotes' % (a.wan, conta[1]))
    if a.modo == 'roteiro' and a.ritmo and ok: tempos([('J%d' % (i + 1), d / ('j%d/quadros.csv' % (i + 1))) for i in range(n)], a.quadros)
    if a.modo == 'roteiro' and ok:
        b = [(d / ('j%d/ponto.paired' % (i + 1))).read_bytes() for i in range(n)]
        print('SINCRONIA:', 'IGUAL em todos, %d bytes' % len(b[0]) if all(x == b[0] for x in b) else 'DIFERENTE')
    if a.fotos and ok:
        from PIL import Image, ImageDraw
        fs = [sorted((d / ('j%d' % (i + 1))).glob('foto-*.ppm')) for i in range(n)]
        nomes = sorted({f.name for x in fs for f in x})
        col = 4; W, H = 240 * n + 6, 172
        folha = Image.new('RGB', (W * col, H * ((len(nomes) + col - 1) // col)), 'gray'); g = ImageDraw.Draw(folha)
        for k, m in enumerate(nomes):
            x, y = k % col * W, k // col * H; g.text((x + 2, y), m[5:11], 'yellow')
            for i in range(n):
                f = d / ('j%d' % (i + 1)) / m
                if f.exists(): folha.paste(Image.open(f), (x + 240 * i, y + 12)); f.unlink()
        folha.save(d / 'folha.png'); print(d / 'folha.png', folha.size)
    sys.exit(0 if ok else 1)


if __name__ == '__main__': main()
