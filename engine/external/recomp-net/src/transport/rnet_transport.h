#ifndef RNET_TRANSPORT_INTERNAL_H
#define RNET_TRANSPORT_INTERNAL_H

#include "recomp_net/config.h"
#include "recomp_net/transport.h"
#include "recomp_net/types.h"
#include "platform/rnet_platform.h"
#include "rnet_netsim.h"
#include "crypto/rnet_secure.h"

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct RNetTransport RNetTransport;

struct RNetTransport
{
    RNetTransportMode mode;
    rnet_socket sock;
    struct sockaddr_in peer;
    struct sockaddr_in pending_peer;
    int peer_known;
    int pending_peer_known;
    int peer_ip_known; /* peer.sin_addr is who may become the peer; its port is not known yet */
    int accept_first_peer;
    /* Host-as-relay: fan-out to every learned seat (slot 0 only). */
    int hub_mode;
    int hub_slot_known[RNET_MAX_SLOTS];
    struct sockaddr_in hub_slot_addr[RNET_MAX_SLOTS];
    /* ICE callbacks filled by ice module when mode == ICE. */
    int (*ice_send)(void *ice_ctx, const rnet_u8 *buf, size_t len);
    int (*ice_recv)(void *ice_ctx, rnet_u8 *buf, size_t cap, size_t *out_len);
    void *ice_ctx;
    /* Who may speak in this LAN hub (rnet_transport_hub_expect). */
    int hub_locked;
    rnet_u32 hub_magic, hub_session, hub_seats;
    rnet_u32 hub_ip[RNET_MAX_SLOTS]; /* network order; 0 = any address */
    rnet_u16 pair_port; /* two seats, listening host: hub_port's rule for the one guest */
    rnet_u16 hub_port[RNET_MAX_SLOTS]; /* network order; 0 = not known. Its packets outrank another port's */
    /* RNET_TRANSPORT_ICE_HUB: one agent per guest seat. ice_send/ice_recv are
     * shared; the per-seat context is hub_ice_ctx[slot] (NULL = no agent). */
    void *hub_ice_ctx[RNET_MAX_SLOTS];
    int hub_rr; /* round-robin recv cursor */
    /* Test-only link simulator; NULL unless RNET_SIM_LATENCY_MS is set.
     * Probed once on first receive rather than at init, because init runs
     * before the process has finished reading its own configuration. */
    RNetNetSim *netsim;
    int netsim_probed;
    /* Encrypted LAN / direct match (rnet_transport_secure). The host holds one
     * link per guest seat; a guest holds link[0], to the host. Once on, nothing
     * leaves in the clear and nothing that is not sealed is read. Survives
     * rnet_transport_shutdown, which every start call goes through. */
    int secure_on, secure_seat; /* this peer's own seat; 0 = the host */
    RNetSecure link[RNET_MAX_SLOTS];
    rnet_u32 secure_refused; /* packets that were not from this match's links */
};

/* seat_mask: the guest seats keys[] is filled for. Host: every guest; guest:
 * its own seat only. Call before starting; ICE modes are refused afterwards. */
int rnet_transport_secure(RNetTransport *t, int seat, const RNetLinkKey keys[RNET_MAX_SLOTS], rnet_u32 seat_mask);

void rnet_transport_init(RNetTransport *t);
void rnet_transport_shutdown(RNetTransport *t);
int rnet_transport_start_lan(RNetTransport *t, const char *bind_hostport, const char *peer_hostport);
/* ICE hub: per-seat agent contexts (non-NULL = seat has an agent), shared
 * send/recv callbacks. Source seat == agent index. */
int rnet_transport_start_ice_hub(RNetTransport *t,
                                 int (*send_fn)(void *, const rnet_u8 *, size_t),
                                 int (*recv_fn)(void *, rnet_u8 *, size_t, size_t *),
                                 void *const ctx[RNET_MAX_SLOTS]);
/* Bind-only LAN hub for host-as-relay (multi-seat fan-out). */
int rnet_transport_start_lan_hub(RNetTransport *t, const char *bind_hostport);
/* Accept only this match's packets, each guest seat (bit in seat_mask) only
 * from its own address, and only what a guest may say. A seat's port is fixed
 * by its first valid packet. guest_ip may be NULL; an entry of 0 accepts any
 * address for that seat. Call after rnet_transport_start_lan_hub. */
void rnet_transport_hub_expect(RNetTransport *t, rnet_u32 magic, rnet_u32 session_id,
                               rnet_u32 seat_mask, const rnet_u32 guest_ip[RNET_MAX_SLOTS],
                               const rnet_u16 guest_port[RNET_MAX_SLOTS]);
int rnet_transport_send(RNetTransport *t, const rnet_u8 *buf, size_t len);
/* Returns bytes read, 0 if would-block/empty, -1 on hard error. */
int rnet_transport_recv(RNetTransport *t, rnet_u8 *buf, size_t cap);
/* Accept the source of the most recently received LAN datagram. */
void rnet_transport_accept_pending_peer(RNetTransport *t);

#ifdef __cplusplus
}
#endif

#endif /* RNET_TRANSPORT_INTERNAL_H */
