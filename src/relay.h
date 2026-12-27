#ifndef SUMMERLINK_RELAY_H
#define SUMMERLINK_RELAY_H
#include "auth.h"
/* SLR1 regional outer envelope. A connected UDP socket must filter the
   regional source. The opaque SLN3 payload still needs sl_auth_receive. */
enum { SL_RELAY_MAX=512,SL_RELAY_ROOM_MAX=16,SL_RELAY_ADMISSION_MS=15000,SL_RELAY_LIFETIME_MS=120000 };
typedef enum { SL_RELAY_HELLO,SL_RELAY_PROOF,SL_RELAY_PEER,SL_RELAY_READY,SL_RELAY_FAILED } sl_relay_phase;
typedef struct {
    sl_crypto crypto;
    char room[SL_RELAY_ROOM_MAX+1];
    uint8_t key[SL_AUTH_KEY],client[SL_AUTH_NONCE],challenge[SL_AUTH_NONCE];
    uint64_t session,started,last_time,next_retry,tx_seq,query,rx_high,rx_seen;
    unsigned player;
    sl_relay_phase phase;
} sl_relay;
bool sl_relay_room(const char *room);
sl_result sl_relay_init(sl_relay *,const sl_crypto *,const char *room,uint64_t session,unsigned player,
                        const uint8_t key[SL_AUTH_KEY],const uint8_t nonce[SL_AUTH_NONCE],uint64_t now);
void sl_relay_clear(sl_relay *);
sl_result sl_relay_tick(sl_relay *,uint64_t now,uint8_t out[SL_RELAY_MAX],size_t *len);
sl_result sl_relay_send(sl_relay *,uint64_t now,const uint8_t *inner,size_t inner_len,uint8_t out[SL_RELAY_MAX],size_t *len);
sl_result sl_relay_receive(sl_relay *,uint64_t now,const uint8_t *wire,size_t wire_len,uint8_t inner[SL_AUTH_MAX],size_t *len);
#endif
