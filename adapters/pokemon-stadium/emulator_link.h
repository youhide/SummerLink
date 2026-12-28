#ifndef SL_EMULATOR_LINK_H
#define SL_EMULATOR_LINK_H
#include "auth.h"
#include "stadium_action.h"
#include "stadium_bridge.h"
#include "relay.h"

/* Linux loopback-only emulator fixture, not a production cartridge bridge. */
typedef struct {
    int fd;
    unsigned role, attempted, dropped, received, exchanged, menu_retries;
    sl_auth auth;
    sl_remote remote;
    sl_relay relay;
    bool encrypted_region;
    uint64_t next_region_input;
    sl_lockstep lockstep;
    sl_input history[SL_WINDOW];
    /* Separate authenticated, explicitly opt-in terminal fixture. */
    uint64_t outcome,remote_outcome,end_tx,end_rx;
    uint32_t end_frame,remote_end_frame;
    unsigned winner,remote_winner,terminal_fill,terminal_sent,terminal_dropped;
    bool outcome_ready,local_end,remote_end,remote_ack,terminal_failed;
    sl_action action_local,action_remote,action_future;
    uint64_t action_tx,action_rx,action_future_seq;
    uint32_t action_next;
    unsigned action_sent,action_dropped;
    sl_stadium_bridge bridge;
    bool bridge_active;
#ifdef SL_PHASE_RACE_TEST
    bool suppress_menu;uint32_t suppress_menu_frame;unsigned suppress_tail_count;
#endif
    bool action_active,action_have,action_ack,action_failed,action_future_have;
} sl_emulator_link;
bool sl_emulator_link_open(sl_emulator_link *, unsigned role, unsigned local_port,
                           unsigned peer_port, const char *private_key_file);
bool sl_emulator_link_open_stadium_relay(sl_emulator_link *,unsigned,unsigned,unsigned,const char *,const char *);
bool sl_emulator_link_exchange(sl_emulator_link *,uint32_t local,uint32_t pair[2]);
bool sl_emulator_link_bridge_phase(sl_emulator_link *,const uint8_t *,size_t);
bool sl_emulator_link_bridge_idle(sl_emulator_link *);
bool sl_emulator_link_bridge_local(sl_emulator_link *,const uint8_t *,size_t,uint8_t *,size_t *);
bool sl_emulator_link_action(sl_emulator_link *,const sl_action *local,sl_action *remote);
bool sl_emulator_link_mark_outcome(sl_emulator_link *,unsigned winner,uint64_t digest);
bool sl_emulator_link_finish(sl_emulator_link *);
void sl_emulator_link_close(sl_emulator_link *);
#endif
