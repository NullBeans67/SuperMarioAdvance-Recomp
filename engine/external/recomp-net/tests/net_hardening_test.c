/*
 * What an uninvited machine on the network can do to a room and to a match:
 * nothing. Loopback only; 127.0.0.2 plays the stranger. Every case is also a
 * plain bug check: malformed, oversized, unsolicited and excessive datagrams.
 *
 * Builds against a tree without net_text.h too (the state before these
 * checks), to show which cases it fails.
 */
#include "recomp_net/lan_beacon.h"
#include "recomp_net/lan_direct.h"
#include "recomp_net/recomp_net.h"
#if defined(__has_include)
#if __has_include("recomp_net/net_text.h")
#include "recomp_net/net_text.h"
#define HARDENED 1
#endif
#endif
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
static rnet_u32 g_rng = 0x1234567u;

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
static void say(rnet_socket s, const struct sockaddr_in *to, const char *text)
{
    (void)rnet_os_sendto(s, text, strlen(text), to);
}

/* ---- socket ------------------------------------------------------------ */
static void socket_case(void)
{
    static rnet_u8 big[4000];
    rnet_u8 buf[1200];
    struct sockaddr_in to = at("127.0.0.1", g_port), src;
    rnet_socket rx = raw("127.0.0.1", g_port), tx = raw("127.0.0.2", g_port + 1);
    int i, wb = 0, n;
    printf("oversized datagrams do not end a drain loop\n");
    for (i = 0; i < 5; ++i)
        (void)rnet_os_sendto(tx, big, sizeof(big), &to);
    (void)rnet_os_sendto(tx, "good", 4, &to);
    nap(20);
    n = rnet_os_recvfrom(rx, buf, sizeof(buf), &src, &wb);
    ck(n == 4 && !memcmp(buf, "good", 4), "the packet behind them is read by the same call");
    rnet_os_socket_destroy(&rx);
    rnet_os_socket_destroy(&tx);
}

/* ---- waiting room ------------------------------------------------------ */
static void room_case(void)
{
    RNetLanLobby h, g;
    RNetLanDirectHost *host = NULL;
    RNetLanDirectGuest *guest = NULL;
    char bh[64], bg[64];
    const unsigned ph = g_port + 2, pg = g_port + 3;
    struct sockaddr_in to_h = at("127.0.0.1", ph), to_g = at("127.0.0.1", pg);
    rnet_socket bad = raw("127.0.0.2", g_port + 4);
    int i, rc, rtt = -1, ev, bad_event = 0;
    RNetLanChatLine line;

    printf("waiting room: strangers cannot answer, start, close or flood it\n");
    memset(&h, 0, sizeof(h));
    memset(&g, 0, sizeof(g));
    strcpy(h.game, "G");
    strcpy(h.game_version, "1");
    strcpy(h.host_name, "Dono");
    snprintf(bh, sizeof(bh), "127.0.0.1:%u", ph);
    snprintf(bg, sizeof(bg), "127.0.0.1:%u", pg);
    strcpy(h.endpoint, bh);
    rc = rnet_lan_direct_guest_join_begin(bh, "G", "1", "", "Vi\x1b\xE2\x80\xAEny\xC3", bg, &guest);
    if (rc != RNET_LAN_DIRECT_OK) { ck(0, "join_begin"); return; }
    say(bad, &to_g, "RNETDJ1\nJOIN_NAK\nfull\n");
    nap(20);
    rc = rnet_lan_direct_guest_join_poll(guest, &g);
    ck(rc == RNET_LAN_DIRECT_PENDING, "a stranger's JOIN_NAK does not turn the guest away");
    say(bad, &to_g, "RNETDJ1\nJOIN_OK\nX\nG\n1\n6.6.6.6:7777\nEvil\nV\n3\n1\n6\n0\n\n");
    nap(20);
    if (rc == RNET_LAN_DIRECT_PENDING)
        rc = rnet_lan_direct_guest_join_poll(guest, &g);
    ck(rc == RNET_LAN_DIRECT_PENDING, "a stranger's JOIN_OK does not become the host");
    if (rc != RNET_LAN_DIRECT_PENDING) { /* old build: start over, seat for real */
        rnet_lan_direct_guest_close(&guest);
        (void)rnet_lan_direct_guest_join_begin(bh, "G", "1", "", "Vi\x1b\xE2\x80\xAEny\xC3", bg, &guest);
    }
    if (rnet_lan_direct_host_open(&host, bh, &h) != RNET_LAN_DIRECT_OK) { ck(0, "host open"); return; }
    for (i = 0; i < 1500; ++i) {
        (void)rnet_lan_direct_host_pump(host, &h, NULL);
        if ((rc = rnet_lan_direct_guest_join_poll(guest, &g)) != RNET_LAN_DIRECT_PENDING)
            break;
        nap(1);
    }
    ck(rc == RNET_LAN_DIRECT_OK, "the real guest is seated");
    ck(!strcmp(h.joiner_name, "Viny?"), "its name arrives without control or reordering characters");

    say(bad, &to_g, "RNETDJ1\nSTART\n1\n1\n1\n1\n7\n");
    say(bad, &to_g, "RNETDJ1\nKICK\n");
    say(bad, &to_g, "RNETDJ1\nCLOSE\n");
    for (i = 0; i < 50; ++i) {
        ev = rnet_lan_direct_guest_pump(guest, &g, NULL);
        if (ev == 1 || ev == 2)
            bad_event = 1;
        nap(1);
    }
    ck(!bad_event && !g.started, "a stranger's START, KICK and CLOSE are ignored");
    say(bad, &to_h, "RNETDJ1\nPONG\n1\n");
    nap(20);
    (void)rnet_lan_direct_host_pump(host, &h, &rtt);
    ck(rtt == -1, "a stranger's PONG does not set the ping");

    /* The real START in the middle of a stranger's flood, on a room that is
     * not pumped meanwhile (a slow frame). */
    h.started = 1;
    h.session_id = SID;
    for (i = 0; i < 40; ++i)
        say(bad, &to_g, "RNETDJ1\nCAPS\n9\n");
    nap(10);
    (void)rnet_lan_direct_host_notify_start(host, &h);
    nap(10);
    for (i = 0; i < 400; ++i)
        say(bad, &to_g, "RNETDJ1\nCAPS\n9\n");
    nap(60);
    ev = rnet_lan_direct_guest_pump(guest, &g, NULL);
    ck(ev == 1 && g.session_id == SID, "START is read in one pump with 440 stranger packets around it");

    /* Chat from the seated guest with hostile text: cleaned on both ends. */
    h.started = 0;
    (void)rnet_lan_direct_guest_send_chat(guest, "id\x07", "oi\x1b[2J \xE2\x80\xAE\xF0\x9F\x98\x80\xFF\x9B fim");
    for (i = 0; i < 30; ++i) {
        (void)rnet_lan_direct_host_pump(host, &h, NULL);
        nap(1);
    }
    memset(&line, 0, sizeof(line));
    ck(rnet_lan_direct_host_take_chat(host, &line) == 1 &&
           !strcmp(line.text, "oi[2J \xF0\x9F\x98\x80?? fim"),
       "chat keeps accents and emoji, loses control and broken bytes");

    /* Fuzz: mutated messages at both ends, from the stranger and, spoof-free,
     * from the guest's own port once its handle is gone. */
    {
        static const char *const seed[] = {
            "RNETDJ1\nJOIN_REQ\nG\n1\n\nA\n", "RNETDJ1\nJOIN_OK\nX\nG\n1\n1.2.3.4:5\nH\nJ\n3\n1\n6\n0\nm\n",
            "RNETDJ1\nSTART\n3\n1\n6\n9\n0\n", "RNETDJ1\nCAPS\n3\n1\n6\n0\nm\n", "RNETDJ1\nROOM\n0\nA\nB\n0\n",
            "RNETDJ1\nCHAT\ni\nf\nt\n", "RNETDJ1\nPING\n123\n", "RNETDJ1\nPONG\n99999999999999999999\n",
            "RNETDJ1\nCAPS\n99999999999999999999\n-9\n4294967297\n-1\n", "RNETDJ1\nSWAPREQ\n", "RNETDJ1\nLEAVE\n"};
        rnet_socket own;
        RNetLanDirectGuest *g2 = NULL;
        rnet_lan_direct_guest_close(&guest);
        own = raw("127.0.0.1", pg);
        (void)rnet_lan_direct_guest_join_begin(bh, "G", "1", "", "Z", NULL, &g2);
        for (i = 0; i < 60000; ++i) {
            char p[2200];
            const char *s = seed[rnd() % (sizeof(seed) / sizeof(seed[0]))];
            size_t n = strlen(s), k = rnd() % 6u;
            memcpy(p, s, n);
            if (rnd() % 8u == 0) {
                memset(p + n, 'A' + (int)(rnd() % 26u), 2000);
                n += rnd() % 2000u;
            }
            while (k--)
                p[rnd() % n] = (char)rnd();
            (void)rnet_os_sendto(rnd() & 1u ? own : bad, p, n, &to_h);
            if (i % 8 == 0) {
                (void)rnet_lan_direct_host_pump(host, &h, &rtt);
                if (g2)
                    (void)rnet_lan_direct_guest_join_poll(g2, &g);
            }
        }
        ck(h.input_delay >= 0 && h.input_delay <= 20, "60,000 mutated messages later the room is still sane");
        rnet_lan_direct_guest_close(&g2);
        rnet_os_socket_destroy(&own);
    }
    rnet_lan_direct_host_close(&host);
    rnet_os_socket_destroy(&bad);
}

/* ---- room list --------------------------------------------------------- */
static void beacon_case(void)
{
    RNetLanBeacon *b = NULL;
    RNetLanBeaconRoom r;
    char p[900];
    int i, ok;
    const unsigned port = g_port + 5;
    rnet_socket bad = raw("127.0.0.2", g_port + 6);
    struct sockaddr_in to = at("127.0.0.1", port);
    printf("room list: a stranger cannot redirect, flood or garble it\n");
    if (rnet_lan_beacon_listen_open(&b, (unsigned short)port) != 0) { ck(0, "listen"); return; }
    /* sent by 127.0.0.2, advertising somebody else's machine */
    say(bad, &to, "RNETBC1\nANNOUNCE\nlan:192.168.1.1:53\n192.168.1.1:53\nG\n1\nSala\npw=0 players=1 max=2 started=0\n");
    nap(20);
    (void)rnet_lan_beacon_listen_pump(b);
    ck(rnet_lan_beacon_count(b) == 0, "a room advertised for another machine's address is refused");
    rnet_lan_beacon_close(&b);
    (void)rnet_lan_beacon_listen_open(&b, (unsigned short)port);
    snprintf(p, sizeof(p), "RNETBC1\nANNOUNCE\nlan:192.168.1.20:7777\n192.168.1.20:7777\nG\n1\n"
                           "Sa\x1b\xE2\x80\xAEla \xC3\xA9\npw=0 players=99999999999 max=-5 started=0 rollback=1 delay=2000000000\n");
    ok = rnet_lan_beacon_listen_inject(b, p, strlen(p)) == 1 && rnet_lan_beacon_get(b, 0, &r) == 1;
    ck(ok && !strcmp(r.room_name, "Sala \xC3\xA9"), "the room name is cleaned");
    ck(ok && r.player_count >= 0 && r.player_count <= 8 && r.max_slots >= 0 && r.max_slots <= 8 &&
           r.input_delay >= 0 && r.input_delay <= 20, "absurd numbers are clamped");
    for (i = 0; i < 400; ++i) {
        snprintf(p, sizeof(p), "RNETBC1\nANNOUNCE\nlan:10.0.%d.%d:7777\n10.0.%d.%d:7777\nG\n1\nX\npw=0 players=1 max=2 started=0\n",
                 i / 250, i % 250 + 1, i / 250, i % 250 + 1);
        (void)rnet_lan_beacon_listen_inject(b, p, strlen(p));
        if (i % 40 == 0)
            nap(2);
    }
    ck(rnet_lan_beacon_lookup(b, "lan:192.168.1.20:7777", p, sizeof(p)) == 1,
       "400 invented rooms do not push the real one off the list");
    for (i = 0; i < 60000; ++i) {
        size_t n;
        int k = (int)(rnd() % 8u);
        snprintf(p, sizeof(p), "RNETBC1\nANNOUNCE\nlan:192.168.1.20:7777\n192.168.1.20:7777\nG\n1\nX\npw=0 players=1 max=2 started=0 rollback=1 delay=3\n");
        n = strlen(p);
        while (k--)
            p[rnd() % n] = (char)rnd();
        (void)rnet_lan_beacon_listen_inject(b, p, rnd() % (n + 1u));
    }
    ck(1, "60,000 mutated announces survived");
    rnet_lan_beacon_close(&b);
    rnet_os_socket_destroy(&bad);
}

/* ---- match ------------------------------------------------------------- */
static void sample(rnet_u32 tick, RNetInputSample *out, void *ctx)
{
    (void)ctx;
    memset(out, 0, sizeof(*out));
    out->size = 2;
    out->bytes[0] = (rnet_u8)tick;
    out->valid = 1;
}
static void publish(rnet_u32 t, const RNetInputSample *s, int n, void *ctx) { (void)t; (void)s; (void)n; (void)ctx; }
static RNetSession *session(int slot)
{
    RNetConfig c;
    RNetHostVTable v;
    rnet_config_init_defaults(&c);
    c.local_slot = (rnet_u8)slot;
    c.input_delay = 3;
    c.session_id = SID;
    c.protocol_magic = MAGIC;
    memset(&v, 0, sizeof(v));
    v.sample_local = sample;
    v.publish = publish;
    return rnet_session_create(&c, &v);
}
static int run_pair(RNetSession *a, RNetSession *b, int frames, rnet_socket bad, const struct sockaddr_in *to, int flood)
{
    static rnet_u8 junk[1300];
    int i, k, done = 0;
    for (i = 0; i < 6000 && done < frames; ++i) {
        rnet_u32 ta, tb;
        for (k = 0; k < flood; ++k)
            (void)rnet_os_sendto(bad, junk, k & 1 ? 1300u : 40u, to);
        rnet_session_pump(a);
        rnet_session_pump(b);
        ta = rnet_session_sim_tick(a);
        tb = rnet_session_sim_tick(b);
        if (rnet_session_is_running(a) && rnet_session_try_admit(a, ta))
            rnet_session_advance(a);
        if (rnet_session_is_running(b) && rnet_session_try_admit(b, tb))
            rnet_session_advance(b);
        done = (int)(rnet_session_sim_tick(a) < rnet_session_sim_tick(b) ? rnet_session_sim_tick(a) : rnet_session_sim_tick(b));
        nap(1);
    }
    return done;
}

static void match_case(void)
{
    RNetSession *a = session(0), *b = session(1), *c;
    rnet_socket bad = raw("127.0.0.2", g_port + 9), peer;
    char ba[64], bb[64], bc[64], pc[64];
    struct sockaddr_in to_a = at("127.0.0.1", g_port + 7), to_c = at("127.0.0.1", g_port + 10);
    rnet_u8 p[1500];
    int i, n, ok;
    rnet_u64 t0, worst = 0;
#ifdef HARDENED
    const char *who = "127.0.0.1:0"; /* what the launcher now passes: the seated guest's address */
#else
    const char *who = "";
#endif
    printf("match: only the seated peer is heard\n");
    snprintf(ba, sizeof(ba), "127.0.0.1:%u", g_port + 7);
    snprintf(bb, sizeof(bb), "127.0.0.1:%u", g_port + 8);
    if (rnet_session_start_lan(a, ba, who) || rnet_session_start_lan(b, bb, ba)) { ck(0, "start"); return; }
    /* worst case: the stranger even knows the session id, and is first */
    n = rnet_proto_encode_hello(p, sizeof(p), MAGIC, SID, 1, 2, 3);
    (void)rnet_os_sendto(bad, p, (size_t)n, &to_a);
    nap(20);
    rnet_session_pump(a);
    ok = run_pair(a, b, 60, bad, &to_a, 0) >= 60;
    ck(ok, "a stranger that speaks first does not take the guest's place");
    if (!ok) { /* old build: again without the stranger, for the next cases */
        rnet_session_destroy(a);
        rnet_session_destroy(b);
        a = session(0);
        b = session(1);
        (void)rnet_session_start_lan(a, ba, who);
        (void)rnet_session_start_lan(b, bb, ba);
        (void)run_pair(a, b, 60, bad, &to_a, 0);
    }
    n = rnet_proto_encode_bye(p, sizeof(p), MAGIC, SID, 1);
    (void)rnet_os_sendto(bad, p, (size_t)n, &to_a);
    nap(20);
    rnet_session_pump(a);
    ck(!rnet_session_peer_disconnected(a, 0), "a stranger's BYE does not end the match");
    i = (int)rnet_session_sim_tick(a);
    ck(run_pair(a, b, i + 200, bad, &to_a, 100) >= i + 200, "200 frames under 100 stranger packets per frame, half oversized");
    /* one pump facing a full socket buffer */
    for (i = 0; i < 20000; ++i)
        (void)rnet_os_sendto(bad, p, 40, &to_a);
    for (i = 0; i < 20; ++i) {
        t0 = rnet_os_monotonic_ms();
        rnet_session_pump(a);
        t0 = rnet_os_monotonic_ms() - t0;
        if (t0 > worst)
            worst = t0;
    }
    printf("        slowest pump with a full buffer: %u ms\n", (unsigned)worst);
    rnet_session_destroy(a);
    rnet_session_destroy(b);

    printf("match: malformed control packets from the peer's own address\n");
    peer = raw("127.0.0.1", g_port + 11);
    c = session(1);
    snprintf(bc, sizeof(bc), "127.0.0.1:%u", g_port + 10);
    snprintf(pc, sizeof(pc), "127.0.0.1:%u", g_port + 11);
    (void)rnet_session_start_lan(c, bc, pc);
    n = rnet_proto_encode_hello(p, sizeof(p), MAGIC, SID, 0, 2, 3);
    (void)rnet_os_sendto(peer, p, (size_t)n, &to_c);
    n = rnet_proto_encode_start(p, sizeof(p), MAGIC, SID, 0xfffffff0u);
    (void)rnet_os_sendto(peer, p, (size_t)n, &to_c);
    nap(20);
    rnet_session_pump(c);
    ck(rnet_session_sim_tick(c) == 0, "START at an absurd tick is refused");
    n = rnet_proto_encode_start(p, sizeof(p), MAGIC, SID, 0);
    (void)rnet_os_sendto(peer, p, (size_t)n, &to_c);
    n = rnet_proto_encode_delay_sync(p, sizeof(p), MAGIC, SID, 255, 0);
    (void)rnet_os_sendto(peer, p, (size_t)n, &to_c);
    nap(20);
    rnet_session_pump(c);
    rnet_session_pump(c);
    ck(rnet_session_is_running(c), "the real START still works");
    rnet_session_advance(c);
    ck(rnet_session_committed_delay(c) <= 20, "a delay of 255 frames is refused");
    /* 30 transfers of 8 MB announced at once */
    t0 = rnet_os_monotonic_ms();
    for (i = 1; i <= 30; ++i) {
        n = rnet_proto_encode_state_begin(p, sizeof(p), MAGIC, SID, 0, 1, 0, (rnet_u32)i, 8u * 1024u * 1024u, 1);
        (void)rnet_os_sendto(peer, p, (size_t)n, &to_c);
    }
    nap(20);
    t0 = rnet_os_monotonic_ms();
    rnet_session_pump(c);
    printf("        one pump with 30 announced 8 MB transfers: %u ms\n", (unsigned)(rnet_os_monotonic_ms() - t0));
    /* every packet type, right checksum, random body: past the checksum gate */
    for (i = 0; i < 200000; ++i) {
        rnet_u32 sum, m = MAGIC, sid = SID;
        int len = 10 + (int)(rnd() % (i % 16 ? 80u : 1100u)), k;
        for (k = 0; k < len; ++k)
            p[k] = rnd() % 3u ? (rnet_u8)rnd() : (rnd() & 1u ? 0xffu : 0u);
        for (k = 0; k < 4; ++k) {
            p[k] = (rnet_u8)(m >> (8 * k));
            p[6 + k] = (rnet_u8)(sid >> (8 * k));
        }
        p[4] = (rnet_u8)(rnd() % 48u);
        p[5] = 0;
        p[10] = (rnet_u8)(rnd() % 3u);
        sum = rnet_proto_checksum(p, (size_t)len);
        for (k = 0; k < 4; ++k)
            p[len + k] = (rnet_u8)(sum >> (8 * k));
        (void)rnet_os_sendto(peer, p, (size_t)len + 4u, &to_c);
        if (i % 32 == 0) {
            rnet_session_pump(c);
            if (rnet_session_try_admit(c, rnet_session_sim_tick(c)))
                rnet_session_advance(c);
        }
    }
    ck(1, "200,000 random packets with a right checksum survived");
    rnet_session_destroy(c);
    rnet_os_socket_destroy(&peer);
    rnet_os_socket_destroy(&bad);
}

#ifdef HARDENED
static void text_case(void)
{
    char o[16], same[32] = "\xF0\x9F\x98\x80\x01 a";
    rnet_u32 a = rnet_random_session_id(), b = rnet_random_session_id();
    int i;
    printf("text and ids\n");
    rnet_text_clean_name(o, sizeof(o), " \xE2\x80\x8B\x07 ", "Jogador");
    ck(!strcmp(o, "Jogador"), "a name of invisible characters becomes the default");
    rnet_text_clean_name(o, 6, "abcd\xC3\xA9", "x");
    ck(!strcmp(o, "abcd"), "a cut never splits a character");
    rnet_text_clean(o, sizeof(o), "\xC0\xAF\xED\xA0\x80");
    ck(!strcmp(o, "?????"), "overlong and surrogate bytes become '?'");
    rnet_text_clean(same, sizeof(same), same);
    ck(!strcmp(same, "\xF0\x9F\x98\x80 a"), "cleaning in place");
    for (i = 0; i < 300000; ++i) {
        char in[40], out[40];
        size_t n = rnd() % 39u, cap = 1u + rnd() % 39u, k, w;
        for (k = 0; k < n; ++k)
            in[k] = (char)rnd();
        in[n] = 0;
        memset(out, 0x55, sizeof(out));
        w = rnet_text_clean(out, cap, in);
        if (w >= cap || out[w] || (cap < 40 && out[cap] != 0x55)) { ck(0, "bounds"); break; }
    }
    ck(i == 300000, "300,000 random strings stay inside the buffer");
    ck(a && b && a != b, "session ids are random and never 0");
}
#endif

int main(void)
{
    g_port = test_free_ports(43000u + (test_pid() % 1500u) * 12u, 12u);
    if (!freopen("net_hardening_test.err", "w", stderr))
        return 2;
    socket_case();
    room_case();
    beacon_case();
    match_case();
#ifdef HARDENED
    text_case();
#endif
    printf("net_hardening_test: %d failure(s)\n", g_failures);
    return g_failures != 0;
}
