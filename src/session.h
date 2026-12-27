#ifndef SUMMERLINK_SESSION_H
#define SUMMERLINK_SESSION_H
#include "summerlink.h"

/* Asynchronous control-transfer plan. A transport must first quiesce/cancel
   bulk transfers and discard stale completions before publishing readiness. */
typedef enum {
    SL_HS_IDLE, SL_HS_DTR_HIGH, SL_HS_WAIT_HIGH, SL_HS_PURGE_RX,
    SL_HS_PURGE_TX, SL_HS_LOCAL_PURGE, SL_HS_DTR_LOW, SL_HS_WAIT_LOW,
    SL_HS_READY, SL_HS_ACTIVE, SL_HS_FAILED
} sl_hs_state;
typedef struct {
    uint64_t token;
    uint8_t request_type, request;
    uint16_t value, index, length;
    bool local_purge;
} sl_hs_op;
typedef struct {
    sl_hs_state state;
    uint64_t token, deadline, next_poll, last_time;
    uint16_t interface_index;
    bool outstanding;
} sl_handshake;
void sl_hs_init(sl_handshake *);
sl_result sl_hs_start(sl_handshake *, uint16_t interface_index,
                      uint64_t now_ms, uint32_t timeout_ms);
sl_result sl_hs_next(sl_handshake *, uint64_t now_ms, sl_hs_op *);
sl_result sl_hs_complete(sl_handshake *, uint64_t token, uint64_t now_ms,
                         bool ok, const uint8_t *data, size_t length);
void sl_hs_disconnect(sl_handshake *);
/* Call exactly once after handshake readiness and host-side quiescence. */
sl_result sl_hs_enable_stream(sl_handshake *, sl_stream *);

/* A bounded stop-and-wait channel for cooperative application messages.
   Sessions are externally established: the ID is not authentication.
   Application state must survive a USB reset for a same-session retry. */
enum { SL_APP_MAX = 64, SL_APP_HEADER = 18, SL_APP_WIRE = SL_APP_MAX + SL_APP_HEADER, SL_APP_TRIES = 4 };
typedef enum { SL_APP_IDLE, SL_APP_PENDING, SL_APP_UNCERTAIN } sl_app_status;
typedef struct {
    uint64_t session, deadline;
    uint32_t sequence;
    uint8_t packet[SL_APP_WIRE];
    size_t length;
    unsigned tries;
    sl_app_status status;
} sl_app_sender;
typedef struct {
    uint64_t session;
    uint32_t next;
    uint8_t last[SL_APP_MAX];
    size_t last_len;
    bool failed;
} sl_app_receiver;
typedef bool (*sl_app_commit_fn)(void *, const uint8_t *, size_t);
void sl_app_sender_init(sl_app_sender *, uint64_t);
void sl_app_receiver_init(sl_app_receiver *, uint64_t);
sl_result sl_app_begin(sl_app_sender *, const uint8_t *, size_t);
sl_result sl_app_send_due(sl_app_sender *, uint64_t now_ms, uint32_t retry_ms,
                          const uint8_t **data, size_t *length);
sl_result sl_app_ack(sl_app_sender *, const uint8_t *, size_t);
void sl_app_disconnect(sl_app_sender *);
sl_result sl_app_receive(sl_app_receiver *, const uint8_t *, size_t,
                          sl_app_commit_fn, void *, uint8_t ack[SL_APP_HEADER]);
#endif
