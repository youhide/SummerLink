#ifndef SUMMERLINK_LAN_H
#define SUMMERLINK_LAN_H
#include "summerlink.h"

/* Bounded peer-input relay for a single trusted-LAN session.
   It does not authenticate a peer or claim that a game consumed an input. */
typedef struct { uint32_t frame; sl_input input; bool valid; } sl_lan_sample;
typedef struct {
    uint64_t session, last_progress, last_sent, last_time;
    uint32_t highest,peer_progress;
    unsigned remote_player;
    sl_lan_sample samples[SL_WINDOW];
    bool have_input, dirty, sent, failed;
} sl_lan;
sl_result sl_lan_init(sl_lan *,uint64_t session,unsigned local_player,uint64_t now_ms);
sl_result sl_lan_receive(sl_lan *,const uint8_t *,size_t,uint64_t now_ms);
/* Coalesce the newest contiguous samples. A bounded periodic resend is useful
   because receipt of a control envelope is not proof that game tick ran. */
sl_result sl_lan_next(sl_lan *,uint64_t now_ms,uint32_t resend_ms,
                      uint8_t out[SL_UDP_MAX],size_t *len);
void sl_lan_sent(sl_lan *,uint64_t now_ms);
bool sl_lan_expired(sl_lan *,uint64_t now_ms,uint32_t idle_ms);
#endif
