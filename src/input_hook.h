#ifndef SUMMERLINK_INPUT_HOOK_H
#define SUMMERLINK_INPUT_HOOK_H
#include "pacing.h"

/* One immutable controller snapshot per simulation tick, not per SI poll or
   VI refresh. A game-specific integration must gate every state mutation. */
typedef struct {
    sl_input input[2];
    uint32_t frame;
    bool active,failed;
} sl_input_hook;
void sl_input_hook_init(sl_input_hook *);
sl_result sl_input_hook_begin(sl_input_hook *,sl_pacer *,sl_game *,uint64_t);
sl_result sl_input_hook_read(const sl_input_hook *,unsigned,sl_input *);
sl_result sl_input_hook_end(sl_input_hook *);
#endif
