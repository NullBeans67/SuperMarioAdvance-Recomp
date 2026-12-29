/*
 * Two to four seats: what an uninvited machine, or a seated player who
 * cheats, can do to the room and to the star that carries the match.
 * Loopback only. 127.0.0.2 plays the stranger.
 */
#include "recomp_net/lan_room.h"
#include "recomp_net/recomp_net.h"
#include "recomp_net/room_code.h"
#include "platform/rnet_platform.h"
#include "free_ports.h"
#include "protocol/rnet_protocol.h"
#include "crypto/rnet_secure.h"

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
static rnet_u32 g_rng = 0x7654321u;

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
        printf("  FAIL  test socket %s:%u\n", ip, port), ++g_failures;
    (void)rnet_os_set_nonblocking(s);
    return s;
}

/* ---- the room's wire, by hand ------------------------------------------ */
enum { JOIN = 1, ROOM, ACK, OP, LEAVE, START, START_ACK, NAK, CLOSE, PING, PONG, CHAT_REQUEST, CHAT_ECHO, CHALLENGE, PUNCH, KEY, ENTER };
typedef struct Msg { rnet_u8 b[4096]; size_t n; } Msg;
static void u32(Msg *m, rnet_u32 v)
{
    int i;
    for (i = 0; i < 4; ++i)
        m->b[m->n++] = (rnet_u8)(v >> (8 * i));
}
static void str(Msg *m, const char *s)
{
    u32(m, (rnet_u32)strlen(s));
    memcpy(m->b + m->n, s, strlen(s));
    m->n += strlen(s);
}
static void head(Msg *m, rnet_u32 op, rnet_u32 epoch, rnet_u32 id, rnet_u32 seq, rnet_u32 rev, rnet_u32 status)
{
    static const rnet_u8 magic[8] = {'R', 'N', 'E', 'T', 'L', 'R', '4', 3};
    memset(m, 0, sizeof(*m));
    memcpy(m->b, magic, 8);
    m->n = 8;
    u32(m, op); u32(m, epoch); u32(m, id); u32(m, seq); u32(m, rev); u32(m, status); u32(m, 0);
}
static void sum(Msg *m)
{
    rnet_u32 c;
    int i;
    memset(m->b + 32, 0, 4);
    c = rnet_proto_checksum(m->b, m->n);
    for (i = 0; i < 4; ++i)
        m->b[32 + i] = (rnet_u8)(c >> (8 * i));
}
static void out(rnet_socket s, const struct sockaddr_in *to, Msg *m)
{
    sum(m);
    (void)rnet_os_sendto(s, m->b, m->n, to);
}
static rnet_u32 rd(const rnet_u8 *p) { return p[0] | (rnet_u32)p[1] << 8 | (rnet_u32)p[2] << 16 | (rnet_u32)p[3] << 24; }
/* ---- one end of the exchange, by hand: what a cheat with the password has */
typedef struct Hand { rnet_u32 id, epoch; RNetHello st; rnet_u8 hello[48]; RNetSecure key; } Hand;
static size_t about(rnet_u8 out[128], rnet_u32 id)
{
    memset(out, 0, 128);
    memcpy(out, "RNETLR4 entry 3", 15);
    out[16] = 'G'; out[18] = '1'; out[20] = (rnet_u8)id; out[21] = (rnet_u8)(id >> 8); out[22] = (rnet_u8)(id >> 16); out[23] = (rnet_u8)(id >> 24);
    return 24;
}
static void hand(Hand *h, rnet_u32 id, const char *password)
{
    rnet_u8 a[128];
    memset(h, 0, sizeof(*h));
    h->id = id;
    if (rnet_secure_hello(&h->st, h->hello, password, a, about(a, id)))
        ck(0, "hello");
}
static void join(Msg *m, const Hand *h, const rnet_u32 *cookie)
{
    int i;
    head(m, JOIN, 0, h->id, 0, 0, 0);
    str(m, "G"); str(m, "1");
    for (i = 0; i < 4; ++i)
        u32(m, cookie ? cookie[i] : 0);
    memcpy(m->b + m->n, h->hello, 48);
    m->n += 48;
}
static size_t seal(rnet_u8 *w, Hand *h, const Msg *m)
{
    int i, n;
    memcpy(w, "RNETLR4\x83", 8);
    for (i = 0; i < 4; ++i)
        w[8 + i] = (rnet_u8)(h->id >> (8 * i));
    n = rnet_secure_seal(&h->key, w, 12, m->b + 8, m->n - 8, w + 12, 4200);
    return n < 0 ? 0 : (size_t)n + 12;
}
static void sealed(rnet_socket s, const struct sockaddr_in *to, Hand *h, const Msg *m)
{
    static rnet_u8 w[4400];
    size_t n = seal(w, h, m);
    if (n)
        (void)rnet_os_sendto(s, w, n, to);
}
static RNetLanRoomPeer *peer[5];
static void pump(int ms)
{
    int i;
    while (ms-- > 0) {
        for (i = 0; i < 5; ++i)
            if (peer[i])
                (void)rnet_lan_room_pump(peer[i]);
        nap(1);
    }
}
static int seats(void)
{
    const RNetLanRoom *r = rnet_lan_room_state(peer[0]);
    int i, n = 0;
    for (i = 0; i < 4; ++i)
        n += r->member[i].id != 0;
    return n;
}
static int slot_gone(rnet_u32 id)
{
    const RNetLanRoom *r = rnet_lan_room_state(peer[0]);
    return r->member[0].id != id && r->member[1].id != id && r->member[2].id != id && r->member[3].id != id;
}
static int host(const char *bind, const char *password, const char *name)
{
    RNetLanRoom r;
    memset(&r, 0, sizeof(r));
    strcpy(r.name, "Sala\xE2\x80\xAE");
    strcpy(r.game, "G");
    strcpy(r.game_version, "1");
    snprintf(r.endpoint, sizeof(r.endpoint), "%s", bind);
    snprintf(r.member[0].name, sizeof(r.member[0].name), "%s", name);
    r.max_slots = 4;
    r.input_delay = 3;
    r.rollback = 1;
    r.input_prediction = 8;
    return rnet_lan_room_host_open(&peer[0], bind, &r, password);
}
static int guest(int i, const char *bind, const char *to, const char *password, const char *name)
{
    return rnet_lan_room_guest_open(&peer[i], bind, to, "G", "1", password, name, 4);
}
static int wait_status(int i, int ms)
{
    int st = 1;
    while (ms-- > 0 && (st = rnet_lan_room_pump(peer[i])) == RNET_LAN_ROOM_PENDING)
        pump(1);
    return st;
}

/* JOIN, CHALLENGE, JOIN, KEY, ENTER with a real socket. 1 when keyed. */
static int hand_enter(Hand *h, rnet_socket s, const struct sockaddr_in *to, const char *password, const char *name)
{
    Msg m;
    rnet_u8 in[4096];
    rnet_u32 cookie[4];
    struct sockaddr_in src;
    RNetLinkKey k;
    int i, wb, n;
    hand(h, rnd() | 1u, password);
    join(&m, h, NULL);
    out(s, to, &m);
    pump(20);
    n = rnet_os_recvfrom(s, in, sizeof(in), &src, &wb);
    if (n != 52 || rd(in + 8) != CHALLENGE)
        return 0;
    h->epoch = rd(in + 12);
    for (i = 0; i < 4; ++i)
        cookie[i] = rd(in + 36 + 4 * i);
    join(&m, h, cookie);
    out(s, to, &m);
    pump(20);
    n = rnet_os_recvfrom(s, in, sizeof(in), &src, &wb);
    if (n != 68 || rd(in + 8) != KEY || rnet_secure_finish(&k, &h->st, in + 36))
        return 0;
    rnet_secure_start(&h->key, &k);
    if (name) {
        head(&m, ENTER, 0, h->id, 0, 0, 0);
        str(&m, name); u32(&m, 4);
        sealed(s, to, h, &m);
        pump(20);
    }
    return 1;
}

static void room_case(void)
{
    char h[64], g[64], text[128];
    struct sockaddr_in to = at("127.0.0.1", g_port), src;
    rnet_socket bad = raw("127.0.0.2", g_port + 1), bad2 = raw("127.0.0.2", g_port + 2);
    Msg m;
    Hand hx;
    rnet_u8 in[4096];
    rnet_u32 cookie[4];
    int i, n, wb, big = 0, entered = 0;
    unsigned short port = 0;

    printf("room of four: strangers\n");
    snprintf(h, sizeof(h), "127.0.0.1:%u", g_port);
    ck(host(h, "segredo", "Do\x7f\xE2\x80\x8Eno") != 0 || !strcmp(rnet_lan_room_state(peer[0])->name, "Sala"), "the host's own texts are cleaned");
    if (!peer[0] && host(h, "segredo", "Dono") != 0) { ck(0, "host open"); return; }

    /* forged sources never see the answer: many JOINs, no seat */
    hand(&hx, 7, "chute");
    for (i = 0; i < 40; ++i) {
        hx.id = 100u + (rnet_u32)i;
        join(&m, &hx, NULL);
        out(bad, &to, &m);
        pump(1);
    }
    ck(seats() == 1, "40 unanswered JOINs take no seat");
    memset(cookie, 0, sizeof(cookie));
    n = 0;
    while (rnet_os_recvfrom(bad, in, sizeof(in), &src, &wb) > 0)
        ++n;
    ck(n > 0 && n <= 40, "at most one short answer per request (no amplification)");
    hx.id = 7;
    join(&m, &hx, NULL);
    out(bad, &to, &m);
    pump(20);
    n = rnet_os_recvfrom(bad, in, sizeof(in), &src, &wb);
    ck(n == 52 && rd(in + 8) == CHALLENGE && (size_t)n < m.n, "the answer is a challenge, smaller than the question");
    for (i = 0; i < 4 && n == 52; ++i)
        cookie[i] = rd(in + 36 + 4 * i);
    join(&m, &hx, cookie);
    out(bad2, &to, &m);
    pump(20);
    n = rnet_os_recvfrom(bad2, in, sizeof(in), &src, &wb);
    ck(n == 52 && rd(in + 8) == CHALLENGE && seats() == 1, "a cookie taken from another address is not accepted");
    join(&m, &hx, cookie);
    out(bad, &to, &m);
    pump(20);
    n = rnet_os_recvfrom(bad, in, sizeof(in), &src, &wb);
    ck(n == 68 && rd(in + 8) == KEY && (size_t)n < m.n && seats() == 1, "with the cookie comes half a key, still smaller, and no seat");
    out(bad, &to, &m);
    pump(20);
    {
        rnet_u8 again[4096];
        n = rnet_os_recvfrom(bad, again, sizeof(again), &src, &wb);
        ck(n == 68 && !memcmp(in, again, 68), "asked again it is the same half: one guess per entry");
    }
    for (i = 0; i < 5; ++i) {
        (void)guest(2, "127.0.0.2:0", h, "errada", "Intruso");
        n = wait_status(2, 3000);
        rnet_lan_room_close(&peer[2]);
        if (n != RNET_LAN_ROOM_PASSWORD) break;
    }
    ck(i == 5 && seats() == 1, "five wrong passwords, five refusals that say so");
    (void)guest(2, "127.0.0.2:0", h, "segredo", "Intruso");
    ck(wait_status(2, 3000) == RNET_LAN_ROOM_BLOCKED && seats() == 1, "then that address is told to wait");
    rnet_lan_room_close(&peer[2]);
    /* and a player elsewhere is not punished for it; its name is cleaned */
    snprintf(g, sizeof(g), "127.0.0.1:%u", g_port + 3);
    ck(guest(1, g, h, "segredo", "Vi\x1b\xE2\x80\xAEny\xC3") == RNET_LAN_ROOM_ARGUMENT, "control characters are refused in one's own name");
    ck(guest(1, g, h, "segredo", "Vi\xE2\x80\xAEny\xC3") == 0 && wait_status(1, 3000) == 0, "the real guest enters");
    ck(!strcmp(rnet_lan_room_state(peer[1])->member[1].name, "Viny?"), "its name arrives without reordering or broken bytes");
    (void)guest(2, "127.0.0.1:0", h, "errada", "Ana");
    ck(wait_status(2, 3000) == RNET_LAN_ROOM_PASSWORD, "a wrong password is refused");
    rnet_lan_room_close(&peer[2]);

    /* speaking for somebody else */
    {
        const RNetLanRoom *r = rnet_lan_room_state(peer[0]);
        rnet_u32 id = r->member[1].id, epoch = r->epoch, rev = r->revision;
        struct sockaddr_in to_g = at("127.0.0.1", g_port + 3);
        head(&m, LEAVE, epoch, id, 0, rev, 0);
        out(bad, &to, &m);
        head(&m, OP, epoch, id, 50, rev, 0);
        u32(&m, 1); u32(&m, 1); u32(&m, r->configuration);
        out(bad, &to, &m);
        head(&m, CLOSE, epoch, id, 0, rev, (rnet_u32)RNET_LAN_ROOM_KICKED);
        out(bad, &to_g, &m);
        head(&m, START, epoch, id, 0, rev + 1, 0);
        out(bad, &to_g, &m);
        {
            /* The same words from the guest's and the host's own addresses,
             * with everything the network shows known, but without the key. */
            Hand no;
            RNetLinkKey k;
            memset(&no, 0, sizeof(no));
            memset(&k, 7, sizeof(k));
            no.id = id;
            rnet_secure_start(&no.key, &k);
            head(&m, LEAVE, epoch, id, 0, rev, 0);
            sealed(bad, &to, &no, &m);
            head(&m, CLOSE, epoch, id, 0, rev, (rnet_u32)RNET_LAN_ROOM_KICKED);
            sealed(bad, &to_g, &no, &m);
        }
        pump(60);
        ck(seats() == 2 && rnet_lan_room_state(peer[0])->ready_mask == 0, "LEAVE and READY in a player's name are ignored");
        ck(rnet_lan_room_pump(peer[1]) == 0 && !rnet_lan_room_state(peer[1])->starting, "CLOSE and START in the host's name are ignored");
    }
    ck(rnet_lan_room_member_address(peer[0], 1, text, sizeof(text), &port) && !strcmp(text, "127.0.0.1") && port == g_port + 3,
       "the host knows each seat's address");
    ck(rnet_lan_room_local_port(peer[1]) == g_port + 3, "a guest knows its own port");
    ck(rnet_lan_room_send_chat(peer[1], "oi \xE2\x80\xAE\xF0\x9F\x98\x80\xFF fim") == 0, "chat");
    pump(60);
    {
        RNetLanChatLine line;
        memset(&line, 0, sizeof(line));
        ck(rnet_lan_room_take_chat(peer[0], &line) == 1 && !strcmp(line.text, "oi \xF0\x9F\x98\x80? fim"), "chat is cleaned");
    }

    /* flood while a second player enters and the ping keeps being measured */
    (void)guest(2, "127.0.0.1:0", h, "segredo", "Ana");
    {
        rnet_u64 worst = 0, t;
        int st = 1, k;
        for (i = 0; i < 3000 && st == RNET_LAN_ROOM_PENDING; ++i) {
            for (k = 0; k < 150; ++k) {
                hx.id = rnd() | 1u;
                join(&m, &hx, NULL);
                if (k & 1) { memset(m.b + m.n, 'x', 1300 - m.n); m.n = 1300; }
                out(bad, &to, &m);
            }
            t = rnet_os_monotonic_ms();
            (void)rnet_lan_room_pump(peer[0]);
            t = rnet_os_monotonic_ms() - t;
            if (t > worst) worst = t;
            (void)rnet_lan_room_pump(peer[1]);
            st = rnet_lan_room_pump(peer[2]);
            nap(1);
        }
        printf("        slowest pump under flood: %u ms\n", (unsigned)worst);
        ck(st == 0 && seats() == 3, "a player still enters under 150 stranger packets per frame");
        ck(worst <= 30, "the flood does not stall the launcher");
    }
    pump(400);
    ck(rnet_lan_room_member_rtt(peer[0], 1) >= 0 && rnet_lan_room_member_rtt(peer[0], 1) < 20, "ping to a seat is measured");
    ck(rnet_lan_room_member_rtt(peer[1], 0) >= 0, "the guest sees its ping to the host");

    /* random valid-checksum packets from a stranger, and from a seated
     * player's own address (its real socket is closed first) */
    {
        rnet_u32 id = rnet_lan_room_state(peer[0])->member[1].id, epoch = rnet_lan_room_state(peer[0])->epoch;
        rnet_socket own;
        Hand cheat;
        RNetLanRoomPeer *keep = peer[1];
        peer[1] = NULL;
        rnet_lan_room_close(&keep); /* leaves; take the seat again by hand below */
        pump(30);
        own = raw("127.0.0.1", g_port + 3);
        (void)id;
        ck(hand_enter(&cheat, own, &to, "segredo", "Trapaca") && seats() == 3, "a hand-made guest with the password enters");
        for (i = 0; i < 120000; ++i) {
            int k = (int)(rnd() % 6u);
            head(&m, 1u + rnd() % 16u, rnd() & 1u ? epoch : rnd(), rnet_lan_room_state(peer[0])->member[rnd() & 3u].id, rnd() % 9u,
                 rnet_lan_room_state(peer[0])->revision, rnd());
            while (k--)
                u32(&m, rnd() & 1u ? rnd() % 40u : rnd());
            if (rnd() % 16u == 0)
                m.n += rnd() % 900u;
            if (rnd() & 3u) {
                sealed(own, &to, &cheat, &m);
                if (slot_gone(cheat.id) && i % 24 == 0) {
                    while (rnet_os_recvfrom(own, in, sizeof(in), &src, &wb) > 0) { }
                    (void)hand_enter(&cheat, own, &to, "segredo", "Trapaca"), ++entered;
                }
            } else
                out(rnd() & 1u ? own : bad, &to, &m);
            if (i % 24 == 0)
                (void)rnet_lan_room_pump(peer[0]);
        }
        big = rnet_lan_room_pump(peer[0]);
        ck(big == 0 && rnet_lan_room_state(peer[0])->member[0].id, "120,000 random packets, three in four sealed with a real key, survived");
        printf("        times the cheat had to come back: %d\n", entered);
        rnet_os_socket_destroy(&own);
    }
    pump(50);

    printf("room of four: a hostile host\n");
    {
        rnet_socket evil;
        struct sockaddr_in to_g;
        char e[64];
        rnet_u32 id = 0;
        for (i = 0; i < 5; ++i)
            rnet_lan_room_close(&peer[i]);
        evil = raw("127.0.0.1", g_port + 4);
        snprintf(e, sizeof(e), "127.0.0.1:%u", g_port + 4);
        (void)guest(1, "127.0.0.1:0", e, "minhasenha", "Ana");
        to_g = at("127.0.0.1", rnet_lan_room_local_port(peer[1]));
        pump(10);
        big = 0;
        while ((n = rnet_os_recvfrom(evil, in, sizeof(in), &src, &wb)) > 0) {
            id = rd(in + 16);
            for (i = 0; i + 10 <= n; ++i)
                if (!memcmp(in + i, "minhasenha", 10))
                    big = 1;
        }
        head(&m, CHALLENGE, 1, id, 0, 0, 0);
        u32(&m, 1); u32(&m, 2); u32(&m, 3); u32(&m, 4);
        out(evil, &to_g, &m);
        pump(250);
        while ((n = rnet_os_recvfrom(evil, in, sizeof(in), &src, &wb)) > 0) {
            hx.id = id;
            memcpy(hx.hello, in + n - 48, 48);
            for (i = 0; i + 10 <= n; ++i)
                if (!memcmp(in + i, "minhasenha", 10))
                    big = 1;
        }
        ck(!big && id, "the password never travels");
        {   /* answers in the host's place, guessing: it learns nothing more */
            rnet_u8 answer[32], a[128];
            RNetLinkKey k;
            int st;
            (void)rnet_secure_answer(&k, answer, hx.hello, "chute", a, about(a, id));
            head(&m, KEY, 1, id, 0, 0, 0);
            memcpy(m.b + m.n, answer, 32);
            m.n += 32;
            out(evil, &to_g, &m);
            pump(20);
            n = rnet_os_recvfrom(evil, in, sizeof(in), &src, &wb);
            rnet_secure_start(&hx.key, &k);
            ck(n > 12 && in[7] == 0x83 && rnet_secure_open(&hx.key, in, 12, in + 12, (size_t)n - 12, m.b, sizeof(m.b)) < 0,
               "a false host cannot read who is entering");
            for (big = 0, i = 0; i + 3 <= n; ++i)
                big |= !memcmp(in + i, "Ana", 3);
            ck(!big, "the player's name is not in the clear");
            head(&m, ROOM, 1, id, 0, 1, 0);
            str(&m, "S"); str(&m, "G"); str(&m, "1"); str(&m, "1.2.3.4:5"); str(&m, "");
            sealed(evil, &to_g, &hx, &m);
            pump(5);
            st = rnet_lan_room_pump(peer[1]);
            ck(st == RNET_LAN_ROOM_PENDING, "nor seat it in a false room");
        }
        /* now one that knows the password and sends invented rooms */
        for (i = 0; i < 120000; ++i) {
            int k = (int)(rnd() % 40u);
            if (i % 24 == 0) {
                if (rnet_lan_room_pump(peer[1]) < 0 || i == 0) {
                    rnet_u8 answer[32], a[128];
                    RNetLinkKey lk;
                    rnet_lan_room_close(&peer[1]);
                    while (rnet_os_recvfrom(evil, in, sizeof(in), &src, &wb) > 0) { }
                    (void)guest(1, "127.0.0.1:0", e, "x", "Ana");
                    to_g = at("127.0.0.1", rnet_lan_room_local_port(peer[1]));
                    (void)rnet_lan_room_pump(peer[1]);
                    while ((n = rnet_os_recvfrom(evil, in, sizeof(in), &src, &wb)) > 0) {
                        id = rd(in + 16);
                        memcpy(hx.hello, in + n - 48, 48);
                    }
                    hx.id = id;
                    head(&m, CHALLENGE, 1, id, 0, 0, 0);
                    u32(&m, 1); u32(&m, 2); u32(&m, 3); u32(&m, 4);
                    out(evil, &to_g, &m);
                    (void)rnet_secure_answer(&lk, answer, hx.hello, "x", a, about(a, id));
                    rnet_secure_start(&hx.key, &lk);
                    head(&m, KEY, 1, id, 0, 0, 0);
                    memcpy(m.b + m.n, answer, 32);
                    m.n += 32;
                    out(evil, &to_g, &m);
                    ++entered;
                }
            }
            head(&m, 1u + rnd() % 18u, 1, id, rnd() % 9u, 1u + rnd() % 4u, 0);
            if (rnd() & 1u) {
                str(&m, "S"); str(&m, "G"); str(&m, "1"); str(&m, "127.0.0.1:9"); str(&m, "");
                u32(&m, rnd() % 6u); u32(&m, rnd() % 5u);
            }
            while (k--)
                u32(&m, rnd() % 3u ? rnd() % 8u : rnd());
            sealed(evil, &to_g, &hx, &m);
        }
        ck(1, "120,000 invented rooms survived");
        rnet_lan_room_close(&peer[1]);
        rnet_os_socket_destroy(&evil);
    }
    rnet_os_socket_destroy(&bad);
    rnet_os_socket_destroy(&bad2);
}

/* ---- outside address, reply code --------------------------------------- */
static void outside_case(void)
{
    char h[64], s[64], text[64];
    rnet_socket stun = raw("127.0.0.1", g_port + 6), out_g = raw("127.0.0.1", g_port + 7), bad = raw("127.0.0.2", g_port + 6);
    struct sockaddr_in src, to = at("127.0.0.1", g_port + 5);
    rnet_u8 in[512], ans[32];
    int n, wb, i, asked = 0;
    printf("internet: outside address and reply code\n");
    snprintf(h, sizeof(h), "127.0.0.1:%u", g_port + 5);
    snprintf(s, sizeof(s), "127.0.0.1:%u", g_port + 6);
    ck(host(h, "x", "Dono") == 0 && rnet_lan_room_public(peer[0], text, sizeof(text)) == -1, "no server asked: no outside address");
    ck(rnet_lan_room_set_stun(peer[0], s) == 0 && rnet_lan_room_public(peer[0], text, sizeof(text)) == 0, "asking");
    pump(5);
    n = rnet_os_recvfrom(stun, in, sizeof(in), &src, &wb);
    ck(n == 20 && in[0] == 0 && in[1] == 1, "one 20-byte question, nothing about the player in it");
    memset(ans, 0, sizeof(ans));
    ans[0] = 1; ans[1] = 1; ans[3] = 12;
    memcpy(ans + 4, in + 4, 16);
    ans[21] = 0x20; ans[23] = 8; ans[25] = 1;
    ans[26] = (rnet_u8)((40001 >> 8) ^ 0x21); ans[27] = (rnet_u8)((40001 & 255) ^ 0x12);
    ans[28] = 200 ^ 0x21; ans[29] = 1 ^ 0x12; ans[30] = 2 ^ 0xA4; ans[31] = 3 ^ 0x42;
    (void)rnet_os_sendto(bad, ans, sizeof(ans), &to);
    pump(10);
    ck(rnet_lan_room_public(peer[0], text, sizeof(text)) == 0, "a stranger's answer is ignored");
    (void)rnet_os_sendto(stun, ans, sizeof(ans), &to);
    pump(10);
    ck(rnet_lan_room_public(peer[0], text, sizeof(text)) == 1 && !strcmp(text, "200.1.2.3:40001"), "the server's answer is the outside address");
    snprintf(s, sizeof(s), "127.0.0.1:%u", g_port + 7);
    ck(rnet_lan_room_punch(peer[0], s) == 0 && rnet_lan_room_punch(peer[0], "239.1.1.1:5") < 0 && rnet_lan_room_punch(peer[0], "255.255.255.255:5") < 0,
       "opens towards a player, never towards a group address");
    pump(700);
    while ((n = rnet_os_recvfrom(out_g, in, sizeof(in), &src, &wb)) > 0)
        asked += n == 36;
    ck(asked >= 2 && asked <= 5, "a few small packets per second reach the player's address");
    rnet_lan_room_close(&peer[0]);
    /* a guest keeps trying long enough for a code to be sent back */
    (void)guest(1, "127.0.0.1:0", "127.0.0.1:9", "x", "Ana");
    rnet_lan_room_set_join_timeout(peer[1], 1000);
    ck(wait_status(1, 4000) == RNET_LAN_ROOM_TIMEOUT, "the join gives up at the time it was given");
    rnet_lan_room_close(&peer[1]);
    rnet_os_socket_destroy(&stun);
    rnet_os_socket_destroy(&out_g);
    rnet_os_socket_destroy(&bad);

    printf("room codes\n");
    {
        char code[RNET_ROOM_CODE_TEXT_MAX], key[RNET_ROOM_CODE_KEY_MAX], k2[RNET_ROOM_CODE_KEY_MAX], ep[32], low[64];
        int bad_codes = 0, okay = 1;
        ck(rnet_room_code_new_key(key) == 0 && strlen(key) == 6, "random key");
        ck(rnet_room_code_encode(code, RNET_ROOM_CODE_HOST_KEY, "200.1.2.3:40001", key) == 0 && strlen(code) == 20 &&
               rnet_room_code_decode(code, ep, sizeof(ep), k2) == RNET_ROOM_CODE_HOST_KEY && !strcmp(ep, "200.1.2.3:40001") && !strcmp(k2, key),
           "a code carries address and key there and back");
        for (i = 0; code[i]; ++i)
            low[i] = (char)(code[i] >= 'A' && code[i] <= 'Z' ? code[i] + 32 : code[i] == '0' ? 'o' : code[i] == '1' ? 'l' : code[i]);
        strcpy(low + i, " \r\n");
        ck(rnet_room_code_decode(low, ep, sizeof(ep), k2) == RNET_ROOM_CODE_HOST_KEY && !strcmp(k2, key), "typed in small letters with o and l");
        ck(rnet_room_code_encode(code, RNET_ROOM_CODE_REPLY, "10.0.0.1:1", NULL) == 0 && rnet_room_code_decode(code, ep, sizeof(ep), k2) == RNET_ROOM_CODE_REPLY && !k2[0], "reply code");
        ck(rnet_room_code_encode(code, 0, "0.0.0.0:7777", NULL) < 0 && rnet_room_code_encode(code, 0, "224.0.0.1:7777", NULL) < 0 && rnet_room_code_encode(code, 0, "1.2.3.4:0", NULL) < 0,
           "addresses nobody can dial make no code");
        (void)rnet_room_code_encode(code, RNET_ROOM_CODE_HOST_KEY, "200.1.2.3:40001", key);
        for (i = 0; i < 20; ++i) {
            char one[32];
            int v;
            if (code[i] == '-') continue;
            for (v = 0; v < 32; ++v) {
                strcpy(one, code);
                one[i] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ"[v];
                if (one[i] != code[i] && rnet_room_code_decode(one, ep, sizeof(ep), k2) >= 0)
                    ++bad_codes;
            }
        }
        printf("        single wrong letters that still pass: %d of 558\n", bad_codes);
        ck(bad_codes <= 6, "one wrong letter is caught");
        for (i = 0; i < 300000 && okay; ++i) {
            char junk[80];
            int k, len = (int)(rnd() % 79u);
            for (k = 0; k < len; ++k)
                junk[k] = (char)(rnd() | 1u);
            junk[len] = 0;
            okay = rnet_room_code_decode(junk, ep, sizeof(ep), k2) <= 2;
        }
        ck(okay, "300,000 random texts survived");
    }
}

/* ---- the star ---------------------------------------------------------- */
static void sample(rnet_u32 tick, RNetInputSample *o, void *ctx)
{
    (void)ctx;
    memset(o, 0, sizeof(*o));
    o->size = 2;
    o->bytes[0] = (rnet_u8)tick;
    o->valid = 1;
}
static void publish(rnet_u32 t, const RNetInputSample *s, int n, void *ctx) { (void)t; (void)s; (void)n; (void)ctx; }
static void link_of(RNetSecure *s, int seat, int is_host)
{
    rnet_u8 secret[32];
    RNetLinkKey k;
    memset(secret, 0x5a, sizeof(secret));
    if (rnet_link_key_from_secret(&k, secret, seat, is_host))
        ck(0, "link key");
    rnet_secure_start(s, &k);
}
static int secure(RNetSession *s, int slot)
{
    RNetLinkKey k[RNET_MAX_SLOTS];
    RNetSecure one;
    int i;
    memset(k, 0, sizeof(k));
    for (i = 1; i < 4; ++i)
        if (!slot || slot == i) {
            link_of(&one, i, !slot);
            k[i] = one.key;
        }
    return rnet_session_secure(s, k, slot ? 1u << slot : 14u);
}
/* A match packet sealed for the hub as `seat`. */
static size_t seal_match(rnet_u8 *w, RNetSecure *key, int seat, const rnet_u8 *p, int n)
{
    memcpy(w, "RNS1", 4);
    w[4] = (rnet_u8)seat;
    n = rnet_secure_seal(key, w, 5, p, (size_t)n, w + 5, 1500);
    return n < 0 ? 0 : (size_t)n + 5;
}
static RNetSession *session(int slot)
{
    RNetConfig c;
    RNetHostVTable v;
    rnet_config_init_defaults(&c);
    c.slot_count = 4;
    c.local_slot = (rnet_u8)slot;
    c.input_delay = 3;
    c.session_id = SID;
    c.protocol_magic = MAGIC;
    memset(&v, 0, sizeof(v));
    v.sample_local = sample;
    v.publish = publish;
    {
        RNetSession *s = rnet_session_create(&c, &v);
        if (secure(s, slot))
            ck(0, "secure");
        return s;
    }
}
static int run(RNetSession **s, int frames, rnet_socket bad, const struct sockaddr_in *to, int flood, const rnet_u8 *p, int n)
{
    static rnet_u8 junk[1300];
    int i, k, done = 0;
    for (i = 0; i < 8000 && done < frames; ++i) {
        for (k = 0; k < flood; ++k)
            (void)rnet_os_sendto(bad, k & 1 ? junk : p, k & 1 ? 1300u : (size_t)n, to);
        done = 0x7fffffff;
        for (k = 0; k < 4; ++k) {
            rnet_session_pump(s[k]);
            if (rnet_session_is_running(s[k]) && rnet_session_try_admit(s[k], rnet_session_sim_tick(s[k])))
                rnet_session_advance(s[k]);
            if ((int)rnet_session_sim_tick(s[k]) < done)
                done = (int)rnet_session_sim_tick(s[k]);
        }
        nap(1);
    }
    return done;
}
static void star_case(void)
{
    RNetSession *s[4];
    char b[4][64];
    char exact[64], hugeport[] = "127.0.0.1:70000", noport[] = "127.0.0.1:";
    const char *who[4] = {"", exact, "127.0.0.1", "127.0.0.1"};
    const char *odd[4] = {"", hugeport, "", ""};
    static const char *const wrong[4] = {"", "127.0.0.1", "0.0.0.0", "127.0.0.1"};
    rnet_socket bad = raw("127.0.0.2", g_port + 14), near_ = raw("127.0.0.1", g_port + 15);
    struct sockaddr_in to = at("127.0.0.1", g_port + 10), to1 = at("127.0.0.1", g_port + 11), src;
    rnet_u8 p[1500], in[1500];
    int i, n, tick, wb, got = 0, gone = 0;
    printf("match of four: only the seated players are heard\n");
    for (i = 0; i < 4; ++i) {
        s[i] = session(i);
        snprintf(b[i], sizeof(b[i]), "127.0.0.1:%u", g_port + 10 + (unsigned)i);
    }
    ck(rnet_session_start_lan_hub_for(s[0], b[0], wrong, 4) < 0, "an address of nobody is refused");
    ck(rnet_session_start_lan_hub_for(s[0], b[0], odd, 4) < 0, "nor is a port that does not exist");
    odd[1] = noport;
    ck(rnet_session_start_lan_hub_for(s[0], b[0], odd, 4) < 0, "nor an empty one");
    snprintf(exact, sizeof(exact), "127.0.0.1:%u", g_port + 11u);
    if (rnet_session_start_lan_hub_for(s[0], b[0], who, 4)) { ck(0, "hub"); return; }
    /* the stranger is first and even knows the session id */
    for (i = 1; i < 4; ++i) {
        n = rnet_proto_encode_hello(p, sizeof(p), MAGIC, SID, (rnet_u8)i, 4, 3);
        (void)rnet_os_sendto(bad, p, (size_t)n, &to);
    }
    /* the seat's own machine, another port, session id and all: it comes first
     * and still has to give way to the address the room knew */
    n = rnet_proto_encode_hello(p, sizeof(p), MAGIC, SID, 1, 4, 3);
    (void)rnet_os_sendto(near_, p, (size_t)n, &to);
    /* from the right machine, but without the session id */
    n = rnet_proto_encode_hello(p, sizeof(p), MAGIC, SID + 1u, 1, 4, 3);
    (void)rnet_os_sendto(near_, p, (size_t)n, &to);
    nap(20);
    rnet_session_pump(s[0]);
    for (i = 1; i < 4; ++i)
        (void)rnet_session_start_lan(s[i], b[i], b[0]);
    ck(run(s, 60, bad, &to, 0, p, n) >= 60, "strangers that speak first take no seat");
    while (rnet_os_recvfrom(near_, in, sizeof(in), &src, &wb) > 0) { /* what it saw before the real player came */ }
    /* every seat's BYE, START and delay change, from a stranger, and in the
     * host's name straight to a guest */
    for (i = 0; i < 4; ++i) {
        n = rnet_proto_encode_bye(p, sizeof(p), MAGIC, SID, (rnet_u8)i);
        (void)rnet_os_sendto(bad, p, (size_t)n, &to);
        (void)rnet_os_sendto(bad, p, (size_t)n, &to1);
        (void)rnet_os_sendto(near_, p, (size_t)n, &to);
        (void)rnet_os_sendto(near_, p, (size_t)n, &to1);
    }
    n = rnet_proto_encode_delay_sync(p, sizeof(p), MAGIC, SID, 20, 0);
    (void)rnet_os_sendto(bad, p, (size_t)n, &to);
    (void)rnet_os_sendto(bad, p, (size_t)n, &to1);
    nap(20);
    tick = (int)rnet_session_sim_tick(s[0]);
    n = rnet_proto_encode_hello(p, sizeof(p), MAGIC, SID, 2, 4, 3);
    ck(run(s, tick + 200, bad, &to, 90, p, n) >= tick + 200, "200 frames under 90 stranger packets per frame");
    for (i = 0; i < 4; ++i) {
        gone |= rnet_session_peer_disconnected(s[i], 0);
        gone |= rnet_session_committed_delay(s[i]) != 3;
    }
    ck(!gone, "nobody was dropped and the delay did not move");
    while (rnet_os_recvfrom(bad, in, sizeof(in), &src, &wb) > 0)
        ++got;
    while (rnet_os_recvfrom(near_, in, sizeof(in), &src, &wb) > 0)
        ++got;
    ck(!got, "nothing of the match was sent to them");

    /* A seated player who cheats: seat 3's own socket speaks for others. */
    rnet_session_destroy(s[3]);
    {
        rnet_socket cheat;
        RNetSecure key; /* seat 3's own, so its packets do open */
        rnet_u8 w[1600];
#define SAY(n) (void)rnet_os_sendto(cheat, w, seal_match(w, &key, 3, p, (n)), &to)
        link_of(&key, 3, 0);
        key.sent = 1000000; /* after whatever the real one sent */
        for (i = 0; i < 20; ++i) { /* deliver seat 3's own goodbye first */
            rnet_session_pump(s[0]); rnet_session_pump(s[1]); rnet_session_pump(s[2]);
            nap(1);
        }
        cheat = raw("127.0.0.1", g_port + 13);
        n = rnet_proto_encode_bye(p, sizeof(p), MAGIC, SID, 1);
        SAY(n);
        n = rnet_proto_encode_bye(p, sizeof(p), MAGIC, SID, 0);
        SAY(n);
        n = rnet_proto_encode_delay_sync(p, sizeof(p), MAGIC, SID, 20, 0);
        SAY(n);
        for (i = 0; i < 30; ++i) {
            rnet_session_pump(s[0]); rnet_session_pump(s[1]); rnet_session_pump(s[2]);
            nap(1);
        }
        ck(!(rnet_session_peer_gone_mask(s[2]) & 3u) && !(rnet_session_peer_gone_mask(s[0]) & 2u),
           "a seated player cannot say goodbye for another or for the host");
        ck(rnet_session_committed_delay(s[1]) == 3 && rnet_session_committed_delay(s[0]) == 3, "nor change the delay");
        for (i = 0; i < 200000; ++i) {
            rnet_u32 c, m = MAGIC, sid = SID;
            int len = 11 + (int)(rnd() % (i % 16 ? 80u : 1100u)), k;
            for (k = 0; k < len; ++k)
                p[k] = rnd() % 3u ? (rnet_u8)rnd() : (rnd() & 1u ? 0xffu : 0u);
            for (k = 0; k < 4; ++k) {
                p[k] = (rnet_u8)(m >> (8 * k));
                p[6 + k] = (rnet_u8)(sid >> (8 * k));
            }
            p[4] = (rnet_u8)(rnd() % 32u);
            p[5] = 0;
            p[10] = (rnet_u8)(rnd() % 8u ? 3 : rnd() % 5u);
            c = rnet_proto_checksum(p, (size_t)len);
            for (k = 0; k < 4; ++k)
                p[len + k] = (rnet_u8)(c >> (8 * k));
            SAY(len + 4);
            if (i % 32 == 0)
                for (k = 0; k < 3; ++k) {
                    rnet_session_pump(s[k]);
                    if (rnet_session_try_admit(s[k], rnet_session_sim_tick(s[k])))
                        rnet_session_advance(s[k]);
                }
        }
        ck(!(rnet_session_peer_gone_mask(s[2]) & 3u), "200,000 random packets from a seated player: the others still stand");
        rnet_os_socket_destroy(&cheat);
    }
    for (i = 0; i < 3; ++i)
        rnet_session_destroy(s[i]);
    rnet_os_socket_destroy(&bad);
    rnet_os_socket_destroy(&near_);
}

int main(void)
{
    g_port = test_free_ports(21000u + (test_pid() % 1500u) * 16u, 16u);
    if (!freopen("room_hardening_test.err", "w", stderr))
        return 2;
    rnet_os_startup();
    room_case();
    outside_case();
    star_case();
    printf("room_hardening_test: %d failure(s)\n", g_failures);
    return g_failures != 0;
}
