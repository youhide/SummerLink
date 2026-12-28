#ifndef SUMMERLINK_REMOTE_H
#define SUMMERLINK_REMOTE_H
#include "auth.h"
#include "stadium_bridge.h"

/* Explicit encrypted remote mode. Existing private-LAN SLN3 and regional
 * listeners do not enable this codec. AES-GCM implementations are supplied
 * by vetted cryptographic libraries, not by this framing layer. */
#define SL_REMOTE_MAGIC "SLE1"
enum { SL_REMOTE_HEADER=24,SL_REMOTE_TAG=16,SL_REMOTE_IV=12,
       SL_REMOTE_MAX=SL_REMOTE_HEADER+SL_AUTH_MAX+SL_REMOTE_TAG,
       SL_REMOTE_RECORD_LIMIT=1<<24 };
typedef bool (*sl_gcm_seal_fn)(const uint8_t key[SL_AUTH_KEY],
    const uint8_t iv[SL_REMOTE_IV],const uint8_t *aad,size_t aad_len,
    const uint8_t *plain,size_t len,uint8_t *cipher,uint8_t tag[SL_REMOTE_TAG]);
typedef bool (*sl_gcm_open_fn)(const uint8_t key[SL_AUTH_KEY],
    const uint8_t iv[SL_REMOTE_IV],const uint8_t *aad,size_t aad_len,
    const uint8_t *cipher,size_t len,const uint8_t tag[SL_REMOTE_TAG],uint8_t *plain);
typedef struct {sl_gcm_seal_fn seal;sl_gcm_open_fn open;} sl_gcm;
typedef struct {
    sl_auth auth;
    sl_gcm gcm;
    uint8_t master[SL_AUTH_KEY],tx_key[SL_AUTH_KEY],rx_key[SL_AUTH_KEY];
    bool ready,failed,stadium;
} sl_remote;
/* Caller must supply a fresh high-entropy PSK and fresh random runtime nonce,
 * never reinitialize/copy a live state, and use this mode on both peers.
 * Transport endpoint binding and rate limits are the caller's responsibility. */
sl_result sl_remote_init(sl_remote *,const sl_crypto *,const sl_gcm *,uint64_t session,
    unsigned role,const uint8_t key[SL_AUTH_KEY],const uint8_t nonce[SL_AUTH_NONCE],uint64_t now);
/* Explicit distinct handshake/traffic domain; the encrypted envelope stays
 * the existing opaque SLE1 shape so SLR2 need not inspect game decisions. */
sl_result sl_remote_init_stadium(sl_remote *,const sl_crypto *,const sl_gcm *,uint64_t,
    unsigned,const uint8_t[SL_AUTH_KEY],const uint8_t[SL_AUTH_NONCE],uint64_t);
typedef enum { SL_REMOTE_INPUT,SL_REMOTE_SEMANTIC } sl_remote_kind;
sl_result sl_remote_stadium_semantic(sl_remote *,uint64_t,const uint8_t *,size_t,uint8_t *,size_t *);
sl_result sl_remote_stadium_receive(sl_remote *,uint64_t,const uint8_t *,size_t,
    uint8_t out[SL_STADIUM_WIRE_MAX],size_t *,sl_remote_kind *);
void sl_remote_clear(sl_remote *);
sl_result sl_remote_control(sl_remote *,uint64_t now,uint8_t out[SL_REMOTE_MAX],size_t *len);
sl_result sl_remote_input(sl_remote *,uint64_t now,const uint8_t *,size_t,uint8_t out[SL_REMOTE_MAX],size_t *len);
sl_result sl_remote_receive(sl_remote *,uint64_t now,const uint8_t *,size_t,uint8_t out[SL_UDP_MAX],size_t *len);
bool sl_remote_expired(sl_remote *,uint64_t now,uint32_t handshake_ms,uint32_t data_ms);
#endif
