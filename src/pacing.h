#ifndef SUMMERLINK_PACING_H
#define SUMMERLINK_PACING_H
#include "game.h"

/* Sampling and simulation are paced separately. Neither clock generates
   catch-up bursts, and a delayed peer never causes speculative ticks. */
typedef struct {
    uint64_t next_sample,next_tick,last;
    uint32_t period_us;
    unsigned lookahead;
    bool failed;
} sl_pacer;
sl_result sl_pacer_init(sl_pacer *,uint32_t period_us,unsigned lookahead,uint64_t now_us);
bool sl_pacer_sample_due(sl_pacer *,uint64_t now_us);
sl_result sl_pacer_tick(sl_pacer *,sl_game *,uint64_t now_us,sl_input out[2]);
#endif
