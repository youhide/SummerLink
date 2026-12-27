#ifndef SUMMERLINK_AUTH_H
#define SUMMERLINK_AUTH_H
#include "summerlink.h"

#define SL_AUTH_MAGIC "SLN3"
/* Versioned, authenticated UDP envelope. Crypto implementations are supplied
   by vetted libraries; this code only handles framing and session/replay state.
   Authentication only: game inputs are not encrypted. */
enum { SL_AUTH_KEY=32,SL_AUTH_NONCE=16,SL_AUTH_TAG=32,SL_AUTH_HEADER=56,
       SL_AUTH_MAX=SL_AUTH_HEADER+SL_UDP_MAX+SL_AUTH_TAG,SL_AUTH_REPLAY=64 };
typedef bool (*sl_hmac_sha256_fn)(const uint8_t key[SL_AUTH_KEY],const uint8_t *,size_t,uint8_t tag[SL_AUTH_TAG]);
typedef bool (*sl_crypto_equal_fn)(const uint8_t *,const uint8_t *,size_t);
typedef struct {
    sl_hmac_sha256_fn hmac;
    sl_crypto_equal_fn equal;
} sl_crypto;
typedef struct {
    sl_crypto crypto;
    uint8_t key[SL_AUTH_KEY],nonce[SL_AUTH_NONCE],peer[SL_AUTH_NONCE],candidate[SL_AUTH_NONCE];
    uint64_t session,started,last_time,last_data,next_hello,next_proof,tx_seq,rx_high,rx_seen;
    unsigned player;
    bool established,proof_pending,failed;
} sl_auth;
/* Nonce must come from a cryptographic random generator after the platform's
   entropy source is enabled. Key is a fresh out-of-band 256-bit secret. */
sl_result sl_auth_init(sl_auth *,const sl_crypto *,uint64_t session,unsigned player,
                       const uint8_t key[SL_AUTH_KEY],const uint8_t nonce[SL_AUTH_NONCE],uint64_t now_ms);
void sl_auth_clear(sl_auth *);
sl_result sl_auth_control(sl_auth *,uint64_t now_ms,uint8_t out[SL_AUTH_MAX],size_t *len);
sl_result sl_auth_input(sl_auth *,uint64_t now_ms,const uint8_t *,size_t,uint8_t out[SL_AUTH_MAX],size_t *len);
/* SL_OK: authenticated fresh input in output; SL_WAIT: valid control handled;
   SL_STALE/SL_BAD: ignored packet unless state.failed is set. */
sl_result sl_auth_receive(sl_auth *,uint64_t now_ms,const uint8_t *,size_t,uint8_t out[SL_UDP_MAX],size_t *len);
bool sl_auth_expired(sl_auth *,uint64_t now_ms,uint32_t handshake_ms,uint32_t data_idle_ms);
#endif
