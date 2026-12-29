/* Ports for a loopback test. Windows sets ranges of ports aside (Hyper-V, WSL),
 * different on every machine, so a fixed or random choice may fail to bind. */
#ifndef RNET_TEST_FREE_PORTS_H
#define RNET_TEST_FREE_PORTS_H
#include "platform/rnet_platform.h"
#include <string.h>

/* First of `count` ports in a row that can all be bound now, from `base` on;
 * `base` itself when none is found, so the test then reports it. */
static unsigned test_free_ports(unsigned base, unsigned count)
{
    unsigned first = base, tries;
    rnet_os_startup();
    for (tries = 0; tries < 400 && first + count < 65535u; ++tries, first += count) {
        unsigned i;
        for (i = 0; i < count; ++i) {
            rnet_socket s = rnet_os_socket_create_dgram();
            struct sockaddr_in a;
            int bad;
            memset(&a, 0, sizeof(a));
            (void)rnet_os_resolve_sockaddr("0.0.0.0", (rnet_u16)(first + i), &a);
            bad = rnet_os_bind(s, &a) != 0;
            rnet_os_socket_destroy(&s);
            if (bad)
                break;
        }
        if (i == count)
            return first;
    }
    return base;
}
#endif
