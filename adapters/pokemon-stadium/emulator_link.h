#ifndef SL_EMULATOR_LINK_H
#define SL_EMULATOR_LINK_H
#include "auth.h"

/* Linux loopback-only emulator fixture, not a production cartridge bridge. */
typedef struct {
    int fd;
    unsigned role, attempted, dropped, received, exchanged;
    sl_auth auth;
    sl_lockstep lockstep;
    sl_input history[SL_WINDOW];
} sl_emulator_link;
bool sl_emulator_link_open(sl_emulator_link *, unsigned role, unsigned local_port,
                           unsigned peer_port, const char *private_key_file);
bool sl_emulator_link_exchange(sl_emulator_link *,uint32_t local,uint32_t pair[2]);
void sl_emulator_link_close(sl_emulator_link *);
#endif
