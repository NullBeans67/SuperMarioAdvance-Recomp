#ifndef RECOMP_NET_LAN_ROOM_H
#define RECOMP_NET_LAN_ROOM_H
#include "recomp_net/lan_lobby.h"
#include "recomp_net/lan_direct.h"
#include "recomp_net/link_key.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Explicitly opted-in 2..4-seat waiting rooms. The existing two-seat
 * lan_lobby/lan_direct APIs and wire remain available to older consumers.
 * One authority, stable random member IDs, revisioned complete rosters and
 * idempotent sequenced requests. Only the host may change caps/start/kick.
 * Not thread-safe: pump and operate on the launcher's owning thread. */
#define RNET_LAN_ROOM_MAX 4
typedef struct RNetLanRoomMember {
    rnet_u32 id; /* 0 means empty; names are never identities */
    char name[RNET_LAN_LOBBY_PLAYER_MAX];
} RNetLanRoomMember;
typedef struct RNetLanRoom {
    char name[RNET_LAN_LOBBY_NAME_MAX];
    char game[RNET_LAN_LOBBY_GAME_MAX];
    char game_version[RNET_LAN_LOBBY_VERSION_MAX];
    char endpoint[RNET_LAN_LOBBY_ENDPOINT_MAX];
    char mod_set[RNET_LAN_LOBBY_MOD_SET_MAX];
    rnet_u32 epoch,revision,configuration,session_id,ready_mask;
    int max_slots,host_slot,input_delay,rollback,input_prediction,session_variant,starting;
    RNetLanRoomMember member[RNET_LAN_ROOM_MAX];
} RNetLanRoom;
typedef struct RNetLanRoomPeer RNetLanRoomPeer;
enum {
    RNET_LAN_ROOM_OK=0, RNET_LAN_ROOM_PENDING=1,
    RNET_LAN_ROOM_IO=-1, RNET_LAN_ROOM_FULL=-2,
    RNET_LAN_ROOM_PASSWORD=-3, RNET_LAN_ROOM_IDENTITY=-4,
    RNET_LAN_ROOM_STARTED=-5, RNET_LAN_ROOM_TIMEOUT=-6,
    RNET_LAN_ROOM_ARGUMENT=-7, RNET_LAN_ROOM_STALE=-8,
    RNET_LAN_ROOM_NOT_READY=-9, RNET_LAN_ROOM_KICKED=-10,
    RNET_LAN_ROOM_CLOSED=-11, RNET_LAN_ROOM_OCCUPIED=-12,
    RNET_LAN_ROOM_BLOCKED=-13, /* too many wrong passwords from this address */
    RNET_LAN_ROOM_CRYPTO=-14, /* the encrypted link could not be agreed: refused, never plain */
    RNET_LAN_ROOM_VARIANT=-15 /* same build, other variant of the game (the part after '+') */
};
/* Joining is a challenge: the host answers a first JOIN with a cookie bound
 * to the sender's address and stores nothing; only a JOIN that returns it goes
 * on to the key exchange. So a forged source address never fills the room.
 * Then both ends run CPace (ephemeral, authenticated by the password, which
 * never crosses the network in any form) and everything after it, the player's
 * name and seat included, is sealed with ChaCha20-Poly1305 (libsodium), one key
 * per direction, each packet accepted once. There is no unencrypted mode. A
 * room without a password is encrypted too, but anybody may enter it, and a
 * machine sitting between the two ends could pose as each to the other.
 * Text from the network is cleaned (net_text.h) before anyone sees it. */
/* Host config supplies identity/caps/seat/name; epoch/revision/IDs are owned
 * by the protocol. Password is private and never included in a roster. */
int rnet_lan_room_host_open(RNetLanRoomPeer**,const char* bind,const RNetLanRoom*,const char* password);
int rnet_lan_room_guest_open(RNetLanRoomPeer**,const char* bind,const char* host,
                             const char* game,const char* version,const char* password,
                             const char* name,int supported_slots);
/* Nonblocking; returns current status (pending joining, okay, or latched
 * terminal error). Continue pumping held rooms and while start is pending. */
/* Versions are "build" or "build+variant": 0 the same, RNET_LAN_ROOM_VARIANT the
 * same build with another variant, RNET_LAN_ROOM_IDENTITY another build. */
int rnet_lan_room_compare_version(const char* a,const char* b);
int rnet_lan_room_pump(RNetLanRoomPeer*);
void rnet_lan_room_close(RNetLanRoomPeer**);
const RNetLanRoom* rnet_lan_room_state(const RNetLanRoomPeer*);
int rnet_lan_room_local_slot(const RNetLanRoomPeer*);
int rnet_lan_room_is_host(const RNetLanRoomPeer*);
int rnet_lan_room_all_ready(const RNetLanRoomPeer*);
int rnet_lan_room_set_ready(RNetLanRoomPeer*,int ready);
/* Only empty destinations are claimed. Occupied-seat trades use the older
 * two-seat API until an explicit consent protocol is supplied here. */
int rnet_lan_room_move(RNetLanRoomPeer*,int from,int to);
int rnet_lan_room_kick(RNetLanRoomPeer*,int slot);
int rnet_lan_room_set_caps(RNetLanRoomPeer*,int delay,int rollback,int prediction,
                           int variant,const char* mod_set);
/* Allocate a fresh session ID and freeze a fully ready roster. Start is
 * retransmitted and acknowledged by every member before host launch_ready.
 * Guests retain their listener briefly and re-ACK retries before handoff.
 * Loss beyond the bounded handshake is a refusal, never a smaller match. */
int rnet_lan_room_start(RNetLanRoomPeer*);
int rnet_lan_room_launch_ready(const RNetLanRoomPeer*);
int rnet_lan_room_member_rtt(const RNetLanRoomPeer*,int slot);
/* Internet play. The room's own socket asks a STUN server ("host:port") how
 * the outside sees it, and keeps asking so the router keeps that mapping. */
int rnet_lan_room_set_stun(RNetLanRoomPeer*,const char* server);
/* "ip:port" seen from outside: 1 known, 0 still asking, -1 no answer. */
int rnet_lan_room_public(const RNetLanRoomPeer*,char* out,size_t cap);
/* Send a few packets towards a player's outside endpoint for 60 seconds, so
 * this side's router lets that player's packets in. */
int rnet_lan_room_punch(RNetLanRoomPeer*,const char* endpoint);
/* Guest: how long an unanswered join keeps trying (default 10 s). */
void rnet_lan_room_set_join_timeout(RNetLanRoomPeer*,int milliseconds);
unsigned short rnet_lan_room_local_port(const RNetLanRoomPeer*);
/* Host: "a.b.c.d" (and the port seen) of the guest in a seat; 0 when empty. */
int rnet_lan_room_member_address(const RNetLanRoomPeer*,int slot,char* out,size_t cap,unsigned short* port);
/* Once rnet_lan_room_launch_ready: the keys of this match, one link per guest.
 * Host: of the guest in `slot`; guest: its own slot, the link to the host.
 * 1 when filled. Wipe with rnet_link_key_wipe after handing them over. */
int rnet_lan_room_match_key(const RNetLanRoomPeer*,int slot,RNetLinkKey* out);
/* Waiting-room chat follows the existing best-effort LAN chat contract:
 * the host supplies the sender's name and ordering, including its own lines.
 * It has no account/report identity and is separate from simulation input. */
int rnet_lan_room_send_chat(RNetLanRoomPeer*,const char* text);
int rnet_lan_room_take_chat(RNetLanRoomPeer*,RNetLanChatLine* out);
#ifdef __cplusplus
}
#endif
#endif
