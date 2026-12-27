#ifndef SUMMERLINK_GAME_H
#define SUMMERLINK_GAME_H
#include "session.h"

/* Cooperative game endpoint. Game state advances only after sl_game_tick
   returns SL_OK. The platform owns controller polling and rendering. */
typedef struct {
    sl_lockstep lockstep;
    sl_app_receiver control;
    sl_input history[SL_WINDOW];
    uint32_t captured,remote_next,offered_next;
    unsigned player;
    bool has_input,failed;
} sl_game;
sl_result sl_game_init(sl_game *,uint64_t session,unsigned player);
sl_result sl_game_capture(sl_game *,sl_input);
/* Capture the next sequential future frame, never overwrite a captured sample. */
sl_result sl_game_capture_next(sl_game *,sl_input);
sl_result sl_game_tick_delayed(sl_game *,unsigned local_lookahead,sl_input out[2]);
size_t sl_game_inputs(sl_game *,uint8_t out[SL_UDP_MAX]);
sl_result sl_game_remote(sl_game *,const uint8_t *,size_t,uint8_t ack[SL_APP_HEADER]);
sl_result sl_game_tick(sl_game *,sl_input out[2]);
#endif
