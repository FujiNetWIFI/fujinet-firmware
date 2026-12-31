#ifndef AFP_TEST_CLIENT_H
#define AFP_TEST_CLIENT_H

#include "afp.h"

/* Starts the library's event loop, unless an earlier call did, and waits until
 * it runs, because it forgets connections made before.  Returns 0 or an error. */
int helper_start_loop(void);

/* An address on this computer, for freeaddrinfo().  NULL on failure. */
struct addrinfo * helper_resolve(int port);

/* Connected but not logged in.  NULL on failure. */
struct afp_server * helper_connect(int port);
int helper_remove(struct afp_server * server);

/* Connects, counts as logged in with AFP 3.2 and has this volume mounted.
 * Returns 0, or -1 on failure. */
int helper_mount_volume(int port, struct afp_volume * volume);
void helper_unmount_volume(struct afp_volume * volume);

#endif /* AFP_TEST_CLIENT_H */
