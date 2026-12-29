#ifndef RNET_SECURE_H
#define RNET_SECURE_H
#include "recomp_net/link_key.h"
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

/* One encrypted link: libsodium's ChaCha20-Poly1305 (IETF), one key and one
 * packet counter per direction. The counter is the nonce, travels in front of
 * the ciphertext and is authenticated; a packet is accepted once, and not at
 * all when it is older than the window. */
enum { RNET_SECURE_COUNTER = 8, RNET_SECURE_TAG = 16, RNET_SECURE_OVERHEAD = 24, RNET_SECURE_WINDOW = 1024 };
typedef struct RNetSecure {
    RNetLinkKey key;
    rnet_u64 sent, top, seen[RNET_SECURE_WINDOW / 64];
    int on;
} RNetSecure;

void rnet_secure_start(RNetSecure* s, const RNetLinkKey* key);
void rnet_secure_wipe(void* p, size_t n);
/* Both return the bytes written to `out`, or -1. `out` must not overlap. */
int rnet_secure_seal(RNetSecure* s, const rnet_u8* ad, size_t ad_len, const rnet_u8* in, size_t n, rnet_u8* out, size_t cap);
int rnet_secure_open(RNetSecure* s, const rnet_u8* ad, size_t ad_len, const rnet_u8* in, size_t n, rnet_u8* out, size_t cap);
/* The key of one match from the room's: never the same twice for one room. */
int rnet_secure_match_key(RNetLinkKey* out, const RNetSecure* room, rnet_u32 session_id, rnet_u32 revision);

/* Room entry: CPace over ristretto255 (Curve25519). Fresh random exponents on
 * both sides every time; equal passwords give equal keys, and someone who
 * watches, or who answers in the host's place, gets nothing to test guesses
 * against at home. */
enum { RNET_HELLO_BYTES = 48, RNET_ANSWER_BYTES = 32 };
typedef struct RNetHello { rnet_u8 state[80]; } RNetHello;
int rnet_secure_hello(RNetHello* h, rnet_u8 hello[RNET_HELLO_BYTES], const char* password, const rnet_u8* context, size_t n);
int rnet_secure_answer(RNetLinkKey* host, rnet_u8 answer[RNET_ANSWER_BYTES], const rnet_u8 hello[RNET_HELLO_BYTES],
                       const char* password, const rnet_u8* context, size_t n);
int rnet_secure_finish(RNetLinkKey* guest, RNetHello* h, const rnet_u8 answer[RNET_ANSWER_BYTES]);

#ifdef __cplusplus
}
#endif
#endif
