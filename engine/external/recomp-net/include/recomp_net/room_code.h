#ifndef RECOMP_NET_ROOM_CODE_H
#define RECOMP_NET_ROOM_CODE_H
#include "recomp_net/types.h"
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
/* A room without a server: "XXXXXX-XXXXXX-XXXXXX" carries the host's outside
 * address and, when the host typed no password, the room's random one. A
 * guest's reply code carries only an address. Letters are read in either case;
 * O, I and L are read as 0 and 1; a mistyped code is refused (10-bit check).
 * A code is not secret from whoever receives it: it names an IP address. */
#define RNET_ROOM_CODE_TEXT_MAX 24
#define RNET_ROOM_CODE_KEY_MAX 8
enum { RNET_ROOM_CODE_HOST=0, RNET_ROOM_CODE_HOST_KEY=1, RNET_ROOM_CODE_REPLY=2 };
/* Six random letters for a room's password. 0 on success. */
int rnet_room_code_new_key(char out[RNET_ROOM_CODE_KEY_MAX]);
/* key: only for HOST_KEY. Returns 0, or -1 for an address nobody can dial. */
int rnet_room_code_encode(char out[RNET_ROOM_CODE_TEXT_MAX],int kind,const char* endpoint,const char* key);
/* Returns the kind, or -1. endpoint receives "a.b.c.d:port". */
int rnet_room_code_decode(const char* text,char* endpoint,size_t cap,char key[RNET_ROOM_CODE_KEY_MAX]);
#ifdef __cplusplus
}
#endif
#endif
