#ifndef SUMMERLINK_RELAY_H
#define SUMMERLINK_RELAY_H
#include "auth.h"
#include "remote.h"
/* SLR1 and explicit SLR2 regional outer envelopes. A connected UDP socket
   must filter regional source. SLR1 payloads still need sl_auth_receive;
   SLR2 payloads require the separate sl_remote_receive endpoint. */
enum { SL_RELAY_MAX=512,SL_RELAY_ROOM_MAX=16,SL_RELAY_ADMISSION_MS=15000,SL_RELAY_LIFETIME_MS=120000,SL_RELAY_STADIUM_LIFETIME_MS=1800000 };
typedef enum { SL_RELAY_HELLO,SL_RELAY_PROOF,SL_RELAY_PEER,SL_RELAY_READY,SL_RELAY_FAILED } sl_relay_phase;
typedef struct {
    sl_crypto crypto;
    char room[SL_RELAY_ROOM_MAX+1];
    uint8_t key[SL_AUTH_KEY],client[SL_AUTH_NONCE],challenge[SL_AUTH_NONCE];
    uint64_t session,started,last_time,next_retry,tx_seq,query,rx_high,rx_seen;
    unsigned player;
    sl_relay_phase phase;
    bool encrypted,stadium;
    uint32_t private_local,private_mask,private_region;
} sl_relay;
bool sl_relay_room(const char *room);
sl_result sl_relay_init(sl_relay *,const sl_crypto *,const char *room,uint64_t session,unsigned player,
                        const uint8_t key[SL_AUTH_KEY],const uint8_t nonce[SL_AUTH_NONCE],uint64_t now);
/* Encrypted mode is loopback engineering only until network/firmware review. */
sl_result sl_relay_init_encrypted(sl_relay *,const sl_crypto *,const char *room,uint64_t session,unsigned player,
                        const uint8_t key[SL_AUTH_KEY],const uint8_t nonce[SL_AUTH_NONCE],uint64_t now);
/* Private encrypted clients require an already verified exact local binding.
 * All addresses/masks are host-order and a different private peer is required. */
sl_result sl_relay_init_encrypted_private(sl_relay *,const sl_crypto *,const char *room,uint64_t session,unsigned player,
                        const uint8_t key[SL_AUTH_KEY],const uint8_t nonce[SL_AUTH_NONCE],uint64_t now,
                        uint32_t local,uint32_t mask,uint32_t regional);
sl_result sl_relay_init_stadium_encrypted(sl_relay *,const sl_crypto *,const char *,uint64_t,unsigned,
    const uint8_t[SL_AUTH_KEY],const uint8_t[SL_AUTH_NONCE],uint64_t);
sl_result sl_relay_init_stadium_encrypted_private(sl_relay *,const sl_crypto *,const char *,uint64_t,unsigned,
    const uint8_t[SL_AUTH_KEY],const uint8_t[SL_AUTH_NONCE],uint64_t,uint32_t,uint32_t,uint32_t);
void sl_relay_clear(sl_relay *);
sl_result sl_relay_tick(sl_relay *,uint64_t now,uint8_t out[SL_RELAY_MAX],size_t *len);
sl_result sl_relay_send(sl_relay *,uint64_t now,const uint8_t *inner,size_t inner_len,uint8_t out[SL_RELAY_MAX],size_t *len);
sl_result sl_relay_receive(sl_relay *,uint64_t now,const uint8_t *wire,size_t wire_len,uint8_t inner[SL_AUTH_MAX],size_t *len);
/* Explicit separate APIs preserve the legacy caller's 142-byte buffer contract. */
sl_result sl_relay_send_encrypted(sl_relay *,uint64_t now,const uint8_t *inner,size_t inner_len,uint8_t out[SL_RELAY_MAX],size_t *len);
sl_result sl_relay_receive_encrypted(sl_relay *,uint64_t now,const uint8_t *wire,size_t wire_len,uint8_t inner[SL_REMOTE_MAX],size_t *len);
#endif
