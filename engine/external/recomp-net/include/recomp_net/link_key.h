#ifndef RECOMP_NET_LINK_KEY_H
#define RECOMP_NET_LINK_KEY_H
#include "recomp_net/types.h"
#ifdef __cplusplus
extern "C" {
#endif

/* The secret keys of one link of a match, between the host and one guest, one
 * per direction. They come from the waiting room (rnet_lan_room_match_key),
 * agreed there with an ephemeral, password-authenticated key exchange; they
 * live in memory only and serve one match. */
typedef struct RNetLinkKey {
    rnet_u8 tx[32], rx[32];
} RNetLinkKey;

/* Without a waiting room (tests, direct command line): the link of `seat` from
 * a 32-byte secret both ends were given out of band, fresh for each match. */
int rnet_link_key_from_secret(RNetLinkKey* out, const rnet_u8 secret[32], int seat, int is_host);
void rnet_link_key_wipe(RNetLinkKey* keys, int count);
/* 1 when the crypto library started on this machine. */
int rnet_link_key_available(void);

#ifdef __cplusplus
}
#endif
#endif
