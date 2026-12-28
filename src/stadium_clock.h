#ifndef SUMMERLINK_STADIUM_CLOCK_H
#define SUMMERLINK_STADIUM_CLOCK_H
#include "summerlink.h"

/* Original replacement for game-specific counter reads, not a cryptographic
   generator. All peers must agree on session and match identifier and invoke
   these domains only inside a confirmed simulation tick. */
typedef enum {
    SL_STADIUM_BATTLE_RANDOM, SL_STADIUM_ACCURACY, SL_STADIUM_AI_SEED,
    SL_STADIUM_CLOCK_DOMAINS
} sl_stadium_domain;
typedef struct {
    uint32_t state[SL_STADIUM_CLOCK_DOMAINS], draws[SL_STADIUM_CLOCK_DOMAINS];
    uint32_t next_tick;
    bool active, failed;
} sl_stadium_clock;
sl_result sl_stadium_clock_init(sl_stadium_clock *,uint64_t session,uint32_t match);
sl_result sl_stadium_clock_begin(sl_stadium_clock *,uint32_t tick);
sl_result sl_stadium_clock_read(sl_stadium_clock *,sl_stadium_domain,uint32_t *);
sl_result sl_stadium_clock_end(sl_stadium_clock *);
#endif
