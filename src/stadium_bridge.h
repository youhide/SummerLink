#ifndef SUMMERLINK_STADIUM_BRIDGE_H
#define SUMMERLINK_STADIUM_BRIDGE_H
#include "auth.h"
#include "stadium_phase.h"
#include "stadium_terminal.h"
enum { SL_STADIUM_WIRE_MAX=116 };
/* Direct private-LAN nonblocking retail bridge. All game-side choices remain
 * in the original cartridge; only a verified remote decision is delivered. */
typedef struct {
    uint64_t session,heartbeat_tx,heartbeat_rx,action_tx,action_rx,end_tx,end_rx;
    uint64_t entered,last_time,pending_since,last_heartbeat,next_heartbeat,next_action,next_previous,next_end;
    uint32_t next,frontier,remote_frontier,final_decision,peer_decision;
    uint8_t menu_tail[SL_UDP_MAX];size_t menu_len;
    uint32_t menu_end;uint64_t next_menu_retry;
    bool menu_frozen;
    unsigned role;
    bool failed,phase,remote_phase,local_have,remote_have,remote_ack,previous_have;
    bool outcome,local_end,remote_end,end_ack,end_delivered;
    sl_action local,remote,previous;
    sl_terminal final,peer_final;
} sl_stadium_bridge;
sl_result sl_stadium_bridge_init(sl_stadium_bridge *,uint64_t,unsigned,uint64_t);
/* Keep only the last local raw window. After the local cartridge phase,
 * replay those exact bytes under fresh authenticated envelopes until the peer
 * confirms the same frontier; never consume new raw input in battle. */
sl_result sl_stadium_bridge_remember_menu(sl_stadium_bridge *,const uint8_t *,size_t);
sl_result sl_stadium_bridge_freeze_menu(sl_stadium_bridge *);
sl_result sl_stadium_bridge_menu_retry(sl_stadium_bridge *,uint64_t,uint8_t *,size_t *);
sl_result sl_stadium_bridge_local(sl_stadium_bridge *,const uint8_t *,size_t,uint64_t);
sl_result sl_stadium_bridge_receive(sl_stadium_bridge *,const sl_auth *,const uint8_t *,size_t,uint64_t);
sl_result sl_stadium_bridge_tick(sl_stadium_bridge *,const sl_auth *,uint64_t,uint8_t *,size_t *);
sl_result sl_stadium_bridge_delivery(sl_stadium_bridge *,uint8_t *,size_t *);
void sl_stadium_bridge_delivered(sl_stadium_bridge *);
bool sl_stadium_bridge_expired(const sl_stadium_bridge *,uint64_t);
#endif
