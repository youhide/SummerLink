#ifndef SUMMERLINK_HOST_H
#define SUMMERLINK_HOST_H
#include "session.h"
#include "stadium_phase.h"
#include "stadium_terminal.h"
#ifdef SL_PARTY_HOST
#include "party_bridge.h"
#endif

typedef struct {
    uint8_t configuration, interface_number, bulk_in, bulk_out;
    uint16_t control_index, in_mps, out_mps;
} sl_usb_device;
/* A strict Full Speed FT232H profile. Raw USB descriptors, no I/O. */
sl_result sl_usb_describe(const uint8_t *device,size_t device_len,
                          const uint8_t *config,size_t config_len,sl_usb_device *);

typedef enum {
    SL_HOST_OFFLINE, SL_HOST_RESET, SL_HOST_ID, SL_HOST_VERSION,
    SL_HOST_READ_ONLY, SL_HOST_APP, SL_HOST_FAULT
} sl_host_state;
enum { SL_HOST_OUT_MAX = 12 + SL_APP_WIRE };
typedef struct {
    sl_host_state state;
    sl_usb_device usb;
    sl_handshake handshake;
    sl_stream stream;
    sl_app_sender app;
    uint64_t epoch, out_token, last_time, deadline;
    uint8_t datatype, version[8];
    uint8_t out[SL_HOST_OUT_MAX];
    size_t out_len;
    bool out_pending, awaiting_response;
    bool game_prepared, game_ready, game_enabled, input_pending;
    uint64_t prepared_session;
    unsigned local_player;
    uint8_t input_packet[SL_UDP_MAX];
    size_t input_length;
    bool semantic_enabled,semantic_started;
    uint8_t semantic_count,semantic_head;
    uint8_t semantic_packet[2][SL_ACTION_SIZE];
    size_t semantic_length[2];
#ifdef SL_PARTY_HOST
    bool party_prepared,party_enabled,party_tx_pending;
    uint8_t party_port,party_mask,party_head,party_count,party_tx_kind;
    uint32_t party_tx_tick;
    uint8_t party_packets[2][SL_PARTY_CART_WIRE],party_tx[SL_PARTY_CART_WIRE];
#endif
} sl_host;
void sl_host_init(sl_host *);
/* The caller has already enumerated a Full Speed device and obtained descriptors.
   Starting/restarting requires physically quiesced transfers, not merely a reset flag. */
sl_result sl_host_attach(sl_host *,const uint8_t *,size_t,const uint8_t *,size_t,uint64_t,uint32_t);
sl_result sl_host_control_next(sl_host *,uint64_t epoch,uint64_t now,sl_hs_op *);
sl_result sl_host_control_done(sl_host *,uint64_t epoch,uint64_t token,uint64_t now,bool,const uint8_t *,size_t);
sl_result sl_host_next_out(sl_host *,uint64_t epoch,uint64_t now,uint32_t timeout,
                           uint64_t *token,const uint8_t **data,size_t *len);
sl_result sl_host_out_done(sl_host *,uint64_t epoch,uint64_t token,uint64_t now,bool,size_t actual);
sl_result sl_host_in(sl_host *,uint64_t epoch,uint64_t now,const uint8_t *,size_t);
sl_result sl_host_tick(sl_host *,uint64_t epoch,uint64_t now);
/* Explicit local opt-in for a cooperating application; session identity must be
   negotiated by the caller. Datatype is not globally allocated. */
sl_result sl_host_arm_app(sl_host *,uint64_t session,uint8_t datatype);
/* Preparing a session stays read-only. Arming requires a matching original
   game input packet observed after the identity probe. */
sl_result sl_host_prepare_game(sl_host *,uint64_t session,uint8_t datatype,unsigned local_player);
bool sl_host_game_ready(const sl_host *);
sl_result sl_host_arm_game(sl_host *,uint64_t session,uint8_t datatype,unsigned local_player);
sl_result sl_host_enable_semantic(sl_host *);
sl_result sl_host_take_semantic(sl_host *,uint8_t *,size_t *);
sl_result sl_host_take_input(sl_host *,uint8_t out[SL_UDP_MAX],size_t *);
sl_result sl_host_queue_app(sl_host *,const uint8_t *,size_t);
#ifdef SL_PARTY_HOST
sl_result sl_host_prepare_party(sl_host *,uint64_t session,uint8_t datatype,unsigned port,unsigned mask);
sl_result sl_host_arm_party(sl_host *,uint64_t session,uint8_t datatype,unsigned port,unsigned mask);
sl_result sl_host_take_party(sl_host *,uint8_t out[SL_PARTY_CART_WIRE]);
sl_result sl_host_queue_party(sl_host *,const uint8_t packet[SL_PARTY_CART_WIRE]);
#endif
void sl_host_detach(sl_host *);
#endif
