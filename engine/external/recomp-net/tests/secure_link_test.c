/*
 * The encrypted link: what somebody between two players can do to it.
 * Reading, changing, repeating, delaying, answering in someone's place and
 * trying to make either end go on without encryption. Loopback only.
 */
#include "recomp_net/lan_room.h"
#include "recomp_net/recomp_net.h"
#include "crypto/rnet_secure.h"
#include "platform/rnet_platform.h"
#include "free_ports.h"
#include "protocol/rnet_protocol.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <process.h>
#define test_pid() ((unsigned)_getpid())
#else
#include <unistd.h>
#define test_pid() ((unsigned)getpid())
#endif

#define MAGIC 0x524E4554u
#define SID 0x5EC2E7u
static int g_failures;
static unsigned g_port;
static rnet_u32 g_rng = 0x13579bdu;
static void ck(int ok, const char *what)
{
    printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    fflush(stdout);
    g_failures += !ok;
}
static rnet_u32 rnd(void)
{
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 17;
    return g_rng ^= g_rng << 5;
}
static void nap(unsigned ms) { rnet_os_sleep_micros(ms * 1000u); }
static struct sockaddr_in at(const char *ip, unsigned port)
{
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    (void)rnet_os_resolve_sockaddr(ip, (rnet_u16)port, &a);
    return a;
}
static rnet_socket raw(const char *ip, unsigned port)
{
    rnet_socket s = rnet_os_socket_create_dgram();
    struct sockaddr_in a = at(ip, port);
    if (rnet_os_bind(s, &a) != 0)
        ck(0, "test socket");
    (void)rnet_os_set_nonblocking(s);
    (void)rnet_os_setsockopt_recvbuf(s, 1 << 20);
    return s;
}
static rnet_u32 rd(const rnet_u8 *p) { return p[0] | (rnet_u32)p[1] << 8 | (rnet_u32)p[2] << 16 | (rnet_u32)p[3] << 24; }

/* ---- keys and window ---------------------------------------------------- */
static void unit_case(void)
{
    RNetHello h;
    RNetLinkKey a, b, m1, m2, m3;
    RNetSecure x, y;
    rnet_u8 hello[48], hello2[48], ans[32], w[300], o[300], keep[1100][40];
    int i, n = 0, bad;
    rnet_u64 t0;
    printf("key exchange and sealed packets\n");
    ck(!rnet_secure_hello(&h, hello, "segredo", hello, 0) && !rnet_secure_answer(&a, ans, hello, "segredo", hello, 0) &&
           !rnet_secure_finish(&b, &h, ans) && !memcmp(a.tx, b.rx, 32) && !memcmp(a.rx, b.tx, 32) && memcmp(a.tx, a.rx, 32),
       "the same password gives both ends the same two keys");
    (void)rnet_secure_hello(&h, hello2, "segredo", hello, 0);
    ck(memcmp(hello, hello2, 48) != 0, "every entry is different");
    (void)rnet_secure_answer(&a, ans, hello2, "outra", hello, 0);
    (void)rnet_secure_finish(&b, &h, ans);
    ck(memcmp(a.tx, b.rx, 32) && memcmp(a.rx, b.tx, 32), "another password gives other keys");
    (void)rnet_secure_hello(&h, hello, "segredo", (const rnet_u8 *)"A", 1);
    (void)rnet_secure_answer(&a, ans, hello, "segredo", (const rnet_u8 *)"B", 1);
    (void)rnet_secure_finish(&b, &h, ans);
    ck(memcmp(a.tx, b.rx, 32) != 0, "so does another game, version or player");
    memset(ans, 0, sizeof(ans));
    (void)rnet_secure_hello(&h, hello, "x", hello, 0);
    memset(hello + 16, 0, 32);
    ck(rnet_secure_finish(&b, &h, ans) < 0 && rnet_secure_answer(&a, ans, hello, "x", hello, 0) < 0, "the degenerate point is refused on both ends");
    memset(ans, 0xff, sizeof(ans));
    (void)rnet_secure_hello(&h, hello, "x", hello, 0);
    ck(rnet_secure_finish(&b, &h, ans) < 0, "so is one that is not on the curve");
    t0 = rnet_os_monotonic_ms();
    for (i = 0; i < 200; ++i)
        (void)rnet_secure_answer(&a, ans, hello, "x", hello, 0);
    printf("        an entry costs the host %.2f ms\n", (double)(rnet_os_monotonic_ms() - t0) / 200);

    (void)rnet_link_key_from_secret(&a, hello, 1, 1);
    (void)rnet_link_key_from_secret(&b, hello, 1, 0);
    rnet_secure_start(&x, &a);
    rnet_secure_start(&y, &b);
    ck(!rnet_secure_match_key(&m1, &x, 5, 9) && !rnet_secure_match_key(&m2, &y, 5, 9) && !rnet_secure_match_key(&m3, &x, 5, 10) &&
           !memcmp(m1.tx, m2.rx, 32) && !memcmp(m1.rx, m2.tx, 32) && memcmp(m1.tx, m3.tx, 32) && memcmp(m1.tx, a.tx, 32),
       "each match has its own keys");
    for (bad = 0, i = 0; i < 1100; ++i) {
        n = rnet_secure_seal(&x, (const rnet_u8 *)"ad", 2, (const rnet_u8 *)"botoes", 6, keep[i], 40);
        bad |= n != 30;
    }
    ck(!bad, "24 bytes more per packet");
    ck(rnet_secure_open(&x, (const rnet_u8 *)"ad", 2, keep[0], 30, o, sizeof(o)) < 0, "a packet sent back to its sender does not open");
    for (i = 0; i < 30 * 8; ++i) {
        memcpy(w, keep[1050], 30);
        w[i / 8] ^= (rnet_u8)(1 << (i % 8));
        bad |= rnet_secure_open(&y, (const rnet_u8 *)"ad", 2, w, 30, o, sizeof(o)) >= 0;
    }
    for (i = 0; i < 30; ++i)
        bad |= rnet_secure_open(&y, (const rnet_u8 *)"ad", 2, keep[1050], (size_t)i, o, sizeof(o)) >= 0;
    ck(!bad && y.top == 0, "no single changed bit nor any cut packet is accepted, and none moves the window");
    ck(rnet_secure_open(&y, (const rnet_u8 *)"aD", 2, keep[1050], 30, o, sizeof(o)) < 0, "the header is protected too");
    ck(rnet_secure_open(&y, (const rnet_u8 *)"ad", 2, keep[1050], 30, o, sizeof(o)) == 6 && !memcmp(o, "botoes", 6), "the untouched one opens");
    {
        int top = 1051; /* the plain rule: once each, none 1,024 or more behind the newest */
        for (bad = 0, i = 0; i < 1100; ++i) {
            const int c = (i * 7) % 1100 + 1, want = c != 1051 && (c > top || top - c < RNET_SECURE_WINDOW);
            if (c > top) top = c;
            bad |= want != (rnet_secure_open(&y, (const rnet_u8 *)"ad", 2, keep[c - 1], 30, o, sizeof(o)) == 6);
        }
    }
    ck(!bad, "out of order: each accepted once, those too old never");
    for (n = i = 0; i < 1100; ++i)
        n += rnet_secure_open(&y, (const rnet_u8 *)"ad", 2, keep[i], 30, o, sizeof(o)) >= 0;
    ck(n == 0, "1,100 repeated packets: none accepted");
    t0 = rnet_os_monotonic_ms();
    for (i = 0; i < 200000; ++i) {
        rnet_u8 c[128];
        (void)rnet_secure_seal(&x, w, 5, w, 90, c, sizeof(c));
        (void)rnet_secure_open(&y, w, 5, c, 114, o, sizeof(o));
    }
    printf("        sealing and opening one 90-byte packet: %.2f us\n", (double)(rnet_os_monotonic_ms() - t0) / 200);
}

/* ---- the middle ---------------------------------------------------------- */
/* A host at `front`'s far side: datagrams from anyone else go to the host, the
 * host's go to the last one who spoke. mode bits below. */
enum { TAMPER = 1, REPLAY = 2, KEEP = 4096 };
typedef struct Middle {
    rnet_socket s;
    struct sockaddr_in host, guest;
    int mode, known, kept;
    unsigned long passed, changed, repeated;
    int leaked;
    const char *look[3];
    struct { rnet_u8 b[1300]; int n, to_host; } *old;
} Middle;
static void middle(Middle *m)
{
    rnet_u8 b[4300];
    struct sockaddr_in src;
    int n, wb, i, k;
    while ((n = rnet_os_recvfrom(m->s, b, sizeof(b), &src, &wb)) >= 0) {
        const int from_host = src.sin_port == m->host.sin_port && src.sin_addr.s_addr == m->host.sin_addr.s_addr;
        const struct sockaddr_in *to = from_host ? &m->guest : &m->host;
        if (!from_host) { m->guest = src; m->known = 1; }
        if (!m->known) continue;
        for (k = 0; k < 3; ++k)
            if (m->look[k])
                for (i = 0; i + (int)strlen(m->look[k]) <= n; ++i)
                    m->leaked |= !memcmp(b + i, m->look[k], strlen(m->look[k]));
        if (n <= 1300 && m->old) {
            i = m->kept < KEEP ? m->kept : (int)(rnd() % KEEP);
            memcpy(m->old[i].b, b, (size_t)n);
            m->old[i].n = n;
            m->old[i].to_host = !from_host;
            m->kept += m->kept < KEEP;
        }
        if ((m->mode & TAMPER) && rnd() % 10u == 0) {
            rnet_u8 c[4300];
            memcpy(c, b, (size_t)n);
            c[rnd() % (unsigned)n] ^= (rnet_u8)(1u << (rnd() & 7u));
            (void)rnet_os_sendto(m->s, c, (size_t)n, to);
            ++m->changed;
            if (rnd() & 1u) continue; /* half the time the good one is lost too */
        }
        (void)rnet_os_sendto(m->s, b, (size_t)n, to);
        ++m->passed;
        if ((m->mode & REPLAY) && m->kept)
            for (k = 0; k < 6; ++k) {
                i = (int)(rnd() % (unsigned)m->kept);
                (void)rnet_os_sendto(m->s, m->old[i].b, (size_t)m->old[i].n, m->old[i].to_host ? &m->host : &m->guest);
                ++m->repeated;
            }
    }
}
static Middle g_mid;
static RNetLanRoomPeer *hostp, *guestp;
static int host(unsigned port, const char *password)
{
    RNetLanRoom r;
    char h[64];
    memset(&r, 0, sizeof(r));
    strcpy(r.name, "Sala"); strcpy(r.game, "G"); strcpy(r.game_version, "1"); strcpy(r.endpoint, "x");
    strcpy(r.member[0].name, "Anfitriao");
    r.max_slots = 2; r.input_delay = 3; r.rollback = 1; r.input_prediction = 8;
    snprintf(h, sizeof(h), "127.0.0.1:%u", port);
    return rnet_lan_room_host_open(&hostp, h, &r, password);
}
static int guest(unsigned port, const char *password)
{
    char h[64];
    snprintf(h, sizeof(h), "127.0.0.1:%u", port);
    return rnet_lan_room_guest_open(&guestp, "127.0.0.1:0", h, "G", "1", password, "Convidado", 4);
}
static int spin(int ms)
{
    int st = 1;
    while (ms-- > 0) {
        if (hostp) (void)rnet_lan_room_pump(hostp);
        middle(&g_mid);
        if (guestp && (st = rnet_lan_room_pump(guestp)) < 0) break;
        middle(&g_mid);
        nap(1);
    }
    return st;
}
static void pair_case(int mode, const char *what);
static RNetLinkKey g_keys[2]; /* of the last room, by host and guest */

static void room_case(void)
{
    RNetLanChatLine line;
    int i, st, chats = 0, tries;
    RNetLinkKey none;
    printf("room through somebody who listens, changes and repeats everything\n");
    g_mid.s = raw("127.0.0.1", g_port + 1);
    g_mid.host = at("127.0.0.1", g_port);
    g_mid.old = calloc(KEEP, sizeof(*g_mid.old));
    g_mid.mode = TAMPER | REPLAY;
    g_mid.look[0] = "senha-secreta"; g_mid.look[1] = "Convidado"; g_mid.look[2] = "mensagem";
    ck(host(g_port, "senha-secreta") == 0, "host");
    for (tries = 0, st = -1; tries < 20 && st != 0; ++tries) {
        rnet_lan_room_close(&guestp);
        (void)guest(g_port + 1, "senha-secreta");
        st = spin(1500);
    }
    printf("        entered at try %d (changing the exchange can only stop it)\n", tries);
    ck(st == 0 && rnet_lan_room_local_slot(guestp) == 1, "the player enters");
    ck(rnet_lan_room_match_key(guestp, 1, &none) == 0 && rnet_lan_room_match_key(hostp, 1, &none) == 0, "no match keys before the match");
    for (i = 0; i < 20; ++i) {
        char text[32];
        snprintf(text, sizeof(text), "mensagem %d", i);
        (void)rnet_lan_room_send_chat(guestp, text);
        st = spin(20);
        while (rnet_lan_room_take_chat(hostp, &line)) ++chats;
    }
    ck(st == 0 && chats >= 10 && chats <= 20, "20 lines of chat: some lost with the changed packets, none twice");
    (void)rnet_lan_room_set_ready(hostp, 1);
    (void)rnet_lan_room_set_ready(guestp, 1);
    for (i = 0; i < 100 && !rnet_lan_room_all_ready(hostp); ++i) st = spin(20);
    ck(st == 0 && rnet_lan_room_start(hostp) == 0, "ready");
    for (i = 0; i < 300 && st == 0 && !(rnet_lan_room_launch_ready(hostp) && rnet_lan_room_launch_ready(guestp)); ++i) st = spin(10);
    ck(rnet_lan_room_match_key(hostp, 1, &g_keys[0]) == 1 && rnet_lan_room_match_key(guestp, 1, &g_keys[1]) == 1 &&
           !memcmp(g_keys[0].tx, g_keys[1].rx, 32) && !memcmp(g_keys[0].rx, g_keys[1].tx, 32),
       "both ends leave with the keys of the same match");
    ck(rnet_lan_room_match_key(hostp, 0, &none) == 0 && rnet_lan_room_match_key(guestp, 0, &none) == 0, "and nobody else's");
    ck(!g_mid.leaked, "password, name and chat never seen on the way");
    printf("        %lu passed, %lu changed, %lu repeated\n", g_mid.passed, g_mid.changed, g_mid.repeated);
    rnet_lan_room_close(&guestp);
    rnet_lan_room_close(&hostp);
    rnet_os_socket_destroy(&g_mid.s);
}

/* ---- without encryption, please ------------------------------------------ */
typedef struct Msg { rnet_u8 b[600]; size_t n; } Msg;
static void u32(Msg *m, rnet_u32 v) { int i; for (i = 0; i < 4; ++i) m->b[m->n++] = (rnet_u8)(v >> (8 * i)); }
static void head(Msg *m, int version, rnet_u32 op, rnet_u32 id, rnet_u32 status)
{
    memset(m, 0, sizeof(*m));
    memcpy(m->b, "RNETLR4", 7);
    m->b[7] = (rnet_u8)version;
    m->n = 8;
    u32(m, op); u32(m, 1); u32(m, id); u32(m, 0); u32(m, 1); u32(m, status); u32(m, 0);
}
static void out(rnet_socket s, const struct sockaddr_in *to, Msg *m)
{
    rnet_u32 c;
    int i;
    memset(m->b + 32, 0, 4);
    c = rnet_proto_checksum(m->b, m->n);
    for (i = 0; i < 4; ++i) m->b[32 + i] = (rnet_u8)(c >> (8 * i));
    (void)rnet_os_sendto(s, m->b, m->n, to);
}
static void downgrade_case(void)
{
    rnet_socket evil;
    struct sockaddr_in to, src;
    rnet_u8 in[600];
    rnet_u32 id;
    Msg m;
    int n, wb, version, i;
    printf("asked to go on without encryption\n");
    for (version = 1; version <= 3; ++version) {
        char what[96];
        evil = raw("127.0.0.1", g_port + 2);
        (void)guest(g_port + 2, "x");
        (void)rnet_lan_room_pump(guestp);
        nap(5);
        n = rnet_os_recvfrom(evil, in, sizeof(in), &src, &wb);
        id = n > 20 ? rd(in + 16) : 0;
        to = src;
        head(&m, version, 2, id, 0); /* ROOM, readable */
        out(evil, &to, &m);
        nap(5);
        snprintf(what, sizeof(what), "a host that answers in the clear (version %d) is refused, and it says why", version);
        ck(id && rnet_lan_room_pump(guestp) == RNET_LAN_ROOM_CRYPTO, what);
        rnet_lan_room_close(&guestp);
        rnet_os_socket_destroy(&evil);
    }
    (void)host(g_port + 3, "");
    evil = raw("127.0.0.1", g_port + 4);
    to = at("127.0.0.1", g_port + 3);
    head(&m, 2, 1, 77, 0); /* JOIN of the unencrypted version */
    for (i = 0; i < 20; ++i) u32(&m, 0);
    out(evil, &to, &m);
    nap(5);
    (void)rnet_lan_room_pump(hostp);
    nap(5);
    n = rnet_os_recvfrom(evil, in, sizeof(in), &src, &wb);
    ck(n == 36 && in[7] == 2 && rd(in + 8) == 8 && (int)rd(in + 28) == RNET_LAN_ROOM_IDENTITY && !rnet_lan_room_state(hostp)->member[1].id,
       "a guest of the unencrypted version is refused in its own words");
    (void)guest(g_port + 3, "");
    g_mid.s = raw("127.0.0.1", g_port + 5); /* idle */
    ck(spin(300) == 0, "an open room, without password, is encrypted as well");
    id = rnet_lan_room_state(guestp)->member[1].id;
    for (version = 2; version <= 3; ++version)
        for (i = 2; i <= 14; ++i) {
            struct sockaddr_in g = at("127.0.0.1", rnet_lan_room_local_port(guestp));
            head(&m, version, (rnet_u32)i, id, (rnet_u32)RNET_LAN_ROOM_CLOSED);
            out(evil, &g, &m);
            out(evil, &to, &m);
        }
    ck(spin(100) == 0 && rnet_lan_room_state(hostp)->member[1].id == id, "readable orders to a room in use are ignored");
    rnet_lan_room_close(&guestp);
    rnet_lan_room_close(&hostp);
    rnet_os_socket_destroy(&evil);
    rnet_os_socket_destroy(&g_mid.s);
}

/* ---- match --------------------------------------------------------------- */
static void sample(rnet_u32 tick, RNetInputSample *o, void *ctx)
{
    memset(o, 0, sizeof(*o));
    o->size = 2;
    o->bytes[0] = (rnet_u8)(tick * 7u + (rnet_u32)(size_t)ctx);
    o->valid = 1;
}
static rnet_u32 g_sum[2];
static void publish(rnet_u32 t, const RNetInputSample *s, int n, void *ctx)
{
    rnet_u32 *h = &g_sum[(size_t)ctx];
    int i;
    if (t >= 600u) return; /* the first to arrive plays on, as in the game: it is what repeats a lost confirmation */
    for (i = 0; i < n; ++i)
        *h = (*h ^ (s[i].bytes[0] + 1u + t)) * 16777619u;
}
static RNetSession *session(int slot, const RNetLinkKey *key)
{
    RNetConfig c;
    RNetHostVTable v;
    RNetLinkKey k[RNET_MAX_SLOTS];
    RNetSession *s;
    rnet_config_init_defaults(&c);
    c.local_slot = (rnet_u8)slot;
    c.input_delay = 3;
    c.session_id = SID;
    c.protocol_magic = MAGIC;
    memset(&v, 0, sizeof(v));
    v.sample_local = sample;
    v.publish = publish;
    v.ctx = (void *)(size_t)slot;
    s = rnet_session_create(&c, &v);
    memset(k, 0, sizeof(k));
    if (key) k[1] = *key;
    if (key && rnet_session_secure(s, k, 2u)) ck(0, "secure");
    return s;
}
static void pair_case(int mode, const char *what)
{
    RNetSession *a = session(0, &g_keys[0]), *b = session(1, &g_keys[1]);
    char ba[64], bb[64], mid[64], line[160];
    int i, done = 0;
    rnet_u32 stop_a = 0, stop_b = 0;
    g_mid.s = raw("127.0.0.1", g_port + 7);
    g_mid.host = at("127.0.0.1", g_port + 6);
    g_mid.mode = mode;
    g_mid.kept = g_mid.known = g_mid.leaked = 0;
    g_mid.passed = g_mid.changed = g_mid.repeated = 0;
    g_mid.look[0] = "TENR"; g_mid.look[1] = g_mid.look[2] = NULL; /* the plain packet's magic */
    g_sum[0] = g_sum[1] = 2166136261u;
    snprintf(ba, sizeof(ba), "127.0.0.1:%u", g_port + 6);
    snprintf(bb, sizeof(bb), "127.0.0.1:%u", g_port + 8);
    snprintf(mid, sizeof(mid), "127.0.0.1:%u", g_port + 7);
    if (rnet_session_start_lan(a, ba, mid) || rnet_session_start_lan(b, bb, mid)) { ck(0, "start"); return; }
    for (i = 0; i < 20000 && done < 600; ++i) {
        rnet_session_pump(a);
        middle(&g_mid);
        rnet_session_pump(b);
        middle(&g_mid);
        if (rnet_session_is_running(a) && rnet_session_try_admit(a, rnet_session_sim_tick(a))) rnet_session_advance(a);
        if (rnet_session_is_running(b) && rnet_session_try_admit(b, rnet_session_sim_tick(b))) rnet_session_advance(b);
        stop_a = rnet_session_sim_tick(a);
        stop_b = rnet_session_sim_tick(b);
        done = (int)(stop_a < stop_b ? stop_a : stop_b);
        nap(1);
    }
    snprintf(line, sizeof(line), "%s: 600 frames, the same buttons on both", what);
    ck(done >= 600 && g_sum[0] == g_sum[1] && !rnet_session_peer_disconnected(a, 0) && !rnet_session_peer_disconnected(b, 0), line);
    ck(!g_mid.leaked, "nothing readable on the way");
    printf("        %lu passed, %lu changed, %lu repeated\n", g_mid.passed, g_mid.changed, g_mid.repeated);
    rnet_session_destroy(a);
    rnet_session_destroy(b);
    rnet_os_socket_destroy(&g_mid.s);
}
static void plain_case(void)
{
    /* one end without keys: neither plays, neither says anything it can read */
    RNetSession *a = session(0, &g_keys[0]), *b = session(1, NULL);
    char ba[64], bb[64];
    int i;
    snprintf(ba, sizeof(ba), "127.0.0.1:%u", g_port + 6);
    snprintf(bb, sizeof(bb), "127.0.0.1:%u", g_port + 8);
    if (rnet_session_start_lan(a, ba, bb) || rnet_session_start_lan(b, bb, ba)) { ck(0, "start"); return; }
    for (i = 0; i < 1500; ++i) {
        rnet_session_pump(a);
        rnet_session_pump(b);
        nap(1);
    }
    ck(!rnet_session_is_running(a) && !rnet_session_is_running(b), "a match does not start with an end that is not encrypted");
    rnet_session_destroy(a);
    rnet_session_destroy(b);
}

int main(void)
{
    g_port = test_free_ports(45100u + (test_pid() % 1500u) * 10u, 10u);
    if (!freopen("secure_link_test.err", "w", stderr))
        return 2;
    rnet_os_startup();
    unit_case();
    room_case();
    downgrade_case();
    printf("match through somebody who changes and repeats\n");
    pair_case(0, "left alone");
    pair_case(TAMPER, "one packet in ten changed");
    pair_case(REPLAY, "six old packets after each one");
    pair_case(TAMPER | REPLAY, "both");
    plain_case();
    free(g_mid.old);
    printf("secure_link_test: %d failure(s)\n", g_failures);
    return g_failures != 0;
}
