#ifndef SUMMERLINK_PARTY_SECURE_H
#define SUMMERLINK_PARTY_SECURE_H
#include "remote.h"

/* Portable client side of the distinct SLP2 trusted-coordinator profile.
 * Crypto is injected through the existing vetted HMAC/AES-GCM interfaces.
 * Caller owns source/endpoint binding, fresh CSPRNG nonce and absolute
 * timeouts. Never copy/reinitialize a live state. Not a firmware START path. */
enum { SL_PARTY_TEXT_MAX=256, SL_PARTY_SECURE_HEADER=26,
       SL_PARTY_SECURE_MAX=SL_PARTY_SECURE_HEADER+SL_PARTY_TEXT_MAX+SL_REMOTE_TAG };
typedef struct {
    sl_crypto crypto;
    sl_gcm gcm;
    uint64_t session,tx,rx_high,rx_seen;
    unsigned role;
    uint8_t key[32],client[16],server[16],tx_key[32],rx_key[32];
    bool challenge,ready,failed;
} sl_party_secure;
sl_result sl_party_secure_init(sl_party_secure *,const sl_crypto *,const sl_gcm *,
    uint64_t session,unsigned role,const uint8_t key[32],const uint8_t nonce[16]);
void sl_party_secure_clear(sl_party_secure *);
/* Fresh handshake retransmission, bounded by caller's timeout/rate policy. */
sl_result sl_party_secure_control(sl_party_secure *,uint8_t out[SL_PARTY_SECURE_MAX],size_t *);
sl_result sl_party_secure_seal(sl_party_secure *,const uint8_t *,size_t,
    uint8_t out[SL_PARTY_SECURE_MAX],size_t *);
/* SL_WAIT means valid handshake control, SL_OK plaintext record,
 * SL_STALE replay, SL_BAD invalid packet/no plaintext. */
sl_result sl_party_secure_receive(sl_party_secure *,const uint8_t *,size_t,
    uint8_t out[SL_PARTY_TEXT_MAX],size_t *);
#endif
