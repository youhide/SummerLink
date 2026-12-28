#ifndef SUMMERLINK_STADIUM_RUNTIME_H
#define SUMMERLINK_STADIUM_RUNTIME_H
#include "cart.h"
#include "game.h"

/* Game-side cartridge endpoint. The game-specific caller must stall its
 * simulation while a poll is pending, and never release it after failure.
 * No USB or network key crosses this interface. */
typedef struct {
    sl_game game;
    sl_cart cart;
    sl_input sample;
    sl_action remote_action;
    sl_terminal remote_terminal;
    uint64_t last_time,deadline,next_send;
    bool started,waiting,captured,failed,action_pending,semantic_mode,terminal_pending;
} sl_stadium_runtime;
void sl_stadium_runtime_init(sl_stadium_runtime *);
sl_result sl_stadium_runtime_start(sl_stadium_runtime *,uint64_t session,unsigned role,
                                 sl_cart_read32,sl_cart_write32,void *,uint64_t now);
sl_result sl_stadium_runtime_poll(sl_stadium_runtime *,sl_input sample,uint64_t now);
sl_result sl_stadium_runtime_step(sl_stadium_runtime *,uint64_t now,sl_input confirmed[2]);
sl_result sl_stadium_runtime_take_terminal(sl_stadium_runtime *,sl_terminal *);
sl_result sl_stadium_runtime_take_action(sl_stadium_runtime *,sl_action *);
sl_result sl_stadium_runtime_enter_actions(sl_stadium_runtime *);
void sl_stadium_runtime_abort(sl_stadium_runtime *);
#endif
