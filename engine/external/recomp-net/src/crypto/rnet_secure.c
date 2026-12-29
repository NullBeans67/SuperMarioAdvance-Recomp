#include "crypto/rnet_secure.h"
#include <sodium.h>
#include <crypto_cpace.h>
#include <string.h>

#define GUEST_ID "recomp-net guest"
#define HOST_ID "recomp-net host"
#define IDS GUEST_ID, sizeof(GUEST_ID) - 1, HOST_ID, sizeof(HOST_ID) - 1
typedef char hello_size[RNET_HELLO_BYTES == crypto_cpace_PUBLICDATABYTES ? 1 : -1];
typedef char answer_size[RNET_ANSWER_BYTES == crypto_cpace_RESPONSEBYTES ? 1 : -1];
typedef char state_size[sizeof(RNetHello) == sizeof(crypto_cpace_state) ? 1 : -1];
typedef char key_size[crypto_aead_chacha20poly1305_ietf_KEYBYTES == 32 && crypto_cpace_SHAREDKEYBYTES == 32 ? 1 : -1];
typedef char tag_size[crypto_aead_chacha20poly1305_ietf_ABYTES == RNET_SECURE_TAG &&
                      crypto_aead_chacha20poly1305_ietf_NPUBBYTES == 12 ? 1 : -1];

int rnet_link_key_available(void) { return sodium_init() >= 0; }
void rnet_secure_wipe(void* p, size_t n) { sodium_memzero(p, n); }
void rnet_link_key_wipe(RNetLinkKey* keys, int count)
{
    if (keys != NULL && count > 0)
        sodium_memzero(keys, sizeof(*keys) * (size_t)count);
}

void rnet_secure_start(RNetSecure* s, const RNetLinkKey* key)
{
    memset(s, 0, sizeof(*s));
    s->key = *key;
    s->on = 1;
}

static void nonce_of(rnet_u8 nonce[12], const rnet_u8 counter[8])
{
    memset(nonce, 0, 4);
    memcpy(nonce + 4, counter, 8);
}

int rnet_secure_seal(RNetSecure* s, const rnet_u8* ad, size_t ad_len, const rnet_u8* in, size_t n, rnet_u8* out, size_t cap)
{
    rnet_u8 nonce[12];
    unsigned long long len = 0;
    int i;
    if (s == NULL || !s->on || n > 65000u || cap < n + RNET_SECURE_OVERHEAD || s->sent == ~(rnet_u64)0)
        return -1;
    ++s->sent; /* never 0, never twice */
    for (i = 0; i < 8; ++i)
        out[i] = (rnet_u8)(s->sent >> (8 * i));
    nonce_of(nonce, out);
    if (crypto_aead_chacha20poly1305_ietf_encrypt(out + RNET_SECURE_COUNTER, &len, in, n, ad, ad_len, NULL, nonce, s->key.tx) != 0)
        return -1;
    return (int)len + RNET_SECURE_COUNTER;
}

int rnet_secure_open(RNetSecure* s, const rnet_u8* ad, size_t ad_len, const rnet_u8* in, size_t n, rnet_u8* out, size_t cap)
{
    rnet_u8 nonce[12];
    rnet_u64 c = 0, bit;
    unsigned long long len = 0;
    size_t word;
    int i;
    if (s == NULL || !s->on || n < RNET_SECURE_OVERHEAD || n > 65535u || cap < n - RNET_SECURE_OVERHEAD)
        return -1;
    for (i = 0; i < 8; ++i)
        c |= (rnet_u64)in[i] << (8 * i);
    if (c == 0 || (c <= s->top && s->top - c >= RNET_SECURE_WINDOW))
        return -1;
    word = (size_t)(c % RNET_SECURE_WINDOW) / 64u;
    bit = (rnet_u64)1 << (c % 64u);
    if (c <= s->top && (s->seen[word] & bit))
        return -1;
    nonce_of(nonce, in);
    if (crypto_aead_chacha20poly1305_ietf_decrypt(out, &len, NULL, in + RNET_SECURE_COUNTER, n - RNET_SECURE_COUNTER,
                                                  ad, ad_len, nonce, s->key.rx) != 0)
        return -1;
    /* Only a genuine packet moves the window. */
    if (c > s->top) {
        if (c - s->top >= RNET_SECURE_WINDOW)
            memset(s->seen, 0, sizeof(s->seen));
        else {
            rnet_u64 k;
            for (k = s->top + 1; k <= c; ++k)
                s->seen[(size_t)(k % RNET_SECURE_WINDOW) / 64u] &= ~((rnet_u64)1 << (k % 64u));
        }
        s->top = c;
    }
    s->seen[word] |= bit;
    return (int)len;
}

static int derive(rnet_u8 out[32], const rnet_u8 key[32], const char* label, rnet_u32 a, rnet_u32 b)
{
    rnet_u8 text[32 + 8];
    size_t n = strlen(label);
    int i;
    memset(text, 0, sizeof(text));
    memcpy(text, label, n < 32 ? n : 32);
    for (i = 0; i < 4; ++i) {
        text[32 + i] = (rnet_u8)(a >> (8 * i));
        text[36 + i] = (rnet_u8)(b >> (8 * i));
    }
    return crypto_generichash(out, 32, text, sizeof(text), key, 32);
}

int rnet_secure_match_key(RNetLinkKey* out, const RNetSecure* room, rnet_u32 session_id, rnet_u32 revision)
{
    if (out == NULL || room == NULL || !room->on)
        return -1;
    return derive(out->tx, room->key.tx, "recomp-net match", session_id, revision) ||
           derive(out->rx, room->key.rx, "recomp-net match", session_id, revision) ? -1 : 0;
}

int rnet_link_key_from_secret(RNetLinkKey* out, const rnet_u8 secret[32], int seat, int is_host)
{
    if (out == NULL || secret == NULL || seat < 1 || sodium_init() < 0)
        return -1;
    return derive(is_host ? out->tx : out->rx, secret, "recomp-net host to guest", (rnet_u32)seat, 0) ||
           derive(is_host ? out->rx : out->tx, secret, "recomp-net guest to host", (rnet_u32)seat, 0) ? -1 : 0;
}

int rnet_secure_hello(RNetHello* h, rnet_u8 hello[RNET_HELLO_BYTES], const char* password, const rnet_u8* context, size_t n)
{
    crypto_cpace_state st;
    int r = crypto_cpace_init() < 0 || crypto_cpace_step1(&st, hello, password, strlen(password), IDS, context, n) != 0;
    if (!r)
        memcpy(h->state, &st, sizeof(st));
    sodium_memzero(&st, sizeof(st));
    return r ? -1 : 0;
}

int rnet_secure_answer(RNetLinkKey* host, rnet_u8 answer[RNET_ANSWER_BYTES], const rnet_u8 hello[RNET_HELLO_BYTES],
                       const char* password, const rnet_u8* context, size_t n)
{
    crypto_cpace_shared_keys k;
    int r = crypto_cpace_init() < 0 || crypto_cpace_step2(answer, hello, &k, password, strlen(password), IDS, context, n) != 0;
    if (!r) {
        memcpy(host->tx, k.server_sk, 32);
        memcpy(host->rx, k.client_sk, 32);
    }
    sodium_memzero(&k, sizeof(k));
    return r ? -1 : 0;
}

int rnet_secure_finish(RNetLinkKey* guest, RNetHello* h, const rnet_u8 answer[RNET_ANSWER_BYTES])
{
    crypto_cpace_state st;
    crypto_cpace_shared_keys k;
    int r;
    memcpy(&st, h->state, sizeof(st));
    r = crypto_cpace_step3(&st, &k, answer) != 0;
    if (!r) {
        memcpy(guest->tx, k.client_sk, 32);
        memcpy(guest->rx, k.server_sk, 32);
    }
    sodium_memzero(&st, sizeof(st));
    sodium_memzero(h, sizeof(*h));
    sodium_memzero(&k, sizeof(k));
    return r ? -1 : 0;
}
