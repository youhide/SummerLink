#ifndef SUMMERLINK_H
#define SUMMERLINK_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

enum { SL_MAX_PAYLOAD = 512, SL_WINDOW = 8 };
typedef enum { SL_OK, SL_BAD, SL_WAIT, SL_STALE, SL_CONFLICT } sl_result;
typedef enum { SL_CMP, SL_ERR, SL_PKT } sl_kind;
typedef bool (*sl_frame_fn)(void *, sl_kind, uint8_t, const uint8_t *, size_t);

/* A failed parser is never resynchronized by searching payload bytes. */
typedef struct {
    uint8_t header[8], payload[SL_MAX_PAYLOAD], pending;
    size_t used, len, received;
    bool active, poisoned;
} sl_stream;
void sl_reset(sl_stream *);
sl_result sl_query(sl_stream *, uint8_t, uint8_t out[12]);
sl_result sl_feed(sl_stream *, const uint8_t *, size_t, sl_frame_fn, void *);
sl_result sl_ftdi_in(sl_stream *, const uint8_t *, size_t, size_t, sl_frame_fn, void *);
void sl_timeout(sl_stream *);

typedef struct { uint16_t buttons; int8_t x, y; } sl_input;
typedef struct {
    uint32_t frame;
    sl_input input[2];
    uint8_t present;
} sl_slot;
typedef struct {
    uint64_t session;
    uint32_t next;
    sl_slot slots[SL_WINDOW];
    bool failed;
} sl_lockstep;
void sl_lockstep_init(sl_lockstep *, uint64_t);
/* A session must restart before frame UINT32_MAX, never wrap. */
sl_result sl_put(sl_lockstep *, unsigned, uint32_t, sl_input);
sl_result sl_take(sl_lockstep *, sl_input out[2]);
#define SL_INPUT_MAGIC "SL02"
#define SL_PROTOCOL_LABEL "SL02/SLN3"
/* SL02: session, player, start frame, cumulative consumed-tick progress and
   1..8 contiguous inputs. Network traffic requires the authenticated wrapper. */
enum { SL_INPUT_HEADER=22, SL_UDP_MAX=SL_INPUT_HEADER + 4 * SL_WINDOW };
typedef struct { uint32_t first,progress; uint8_t count,player; sl_input input[SL_WINDOW]; } sl_input_packet;
sl_result sl_decode_inputs(uint64_t session,unsigned expected_player,const uint8_t *,size_t,sl_input_packet *);
size_t sl_encode_progress(uint8_t out[SL_UDP_MAX],uint64_t,unsigned,uint32_t,uint32_t,const sl_input *,size_t);
/* Raw input-only test helper; carries zero consumed progress. */
size_t sl_encode(uint8_t out[SL_UDP_MAX], uint64_t, unsigned, uint32_t, const sl_input *, size_t);
sl_result sl_receive(sl_lockstep *, unsigned expected_player, const uint8_t *, size_t);
#endif
