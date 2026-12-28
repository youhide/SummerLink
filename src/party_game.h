#ifndef SUMMERLINK_PARTY_GAME_H
#define SUMMERLINK_PARTY_GAME_H
#include <stdbool.h>
#include <stdint.h>

/* Original portable four-controller state consumer. The transport must
 * authenticate and confirm the entire 16-byte vector before calling step.
 * This is independent of the two-controller retail and firmware profiles. */
typedef struct {
    uint32_t tick;
    uint8_t mask;
    uint16_t x[4], y[4], points[4];
    bool failed;
} sl_party_game;
bool sl_party_game_init(sl_party_game *, uint8_t mask);
bool sl_party_game_step(sl_party_game *, uint32_t tick, const uint8_t ports[16]);
void sl_party_game_snapshot(const sl_party_game *, uint8_t out[28]);
#endif
