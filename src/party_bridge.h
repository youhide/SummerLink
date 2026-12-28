#ifndef SUMMERLINK_PARTY_BRIDGE_H
#define SUMMERLINK_PARTY_BRIDGE_H
#include "party_secure.h"
#include "party_game.h"

/* Distinct SLP4 raw cartridge mailbox for the original four-controller
 * demo, paired with SLP2 encrypted coordinator links. One outstanding
 * immutable vector. No arbitrary-game compatibility or physical approval. */
enum { SL_PARTY_CART_WIRE=48,SL_PARTY_OFFER=1,SL_PARTY_BUNDLE=2,
       SL_PARTY_RECEIPT=3,SL_PARTY_END=4,SL_PARTY_TERMINAL=5 };
typedef struct {
    sl_party_secure secure;
    sl_party_game game;
    uint64_t last_time,deadline,next_send;
    uint32_t total;
    uint8_t port,mask,local[4],vector[16],last_vector[16],snapshot[28];
    bool offered,bundle,delivery_pending,delivered,terminal_pending,done,ack_toggle,failed;
} sl_party_bridge;
bool sl_party_cart_encode(uint8_t out[SL_PARTY_CART_WIRE],uint64_t session,unsigned port,
    unsigned mask,unsigned kind,uint32_t tick,const uint8_t *payload,size_t len);
bool sl_party_cart_decode(const uint8_t *,size_t,uint64_t session,unsigned port,
    unsigned mask,unsigned *kind,uint32_t *tick,const uint8_t **payload);
sl_result sl_party_bridge_init(sl_party_bridge *,const sl_crypto *,const sl_gcm *,
    uint64_t session,unsigned role,unsigned port,unsigned mask,uint32_t total,
    const uint8_t key[32],const uint8_t nonce[16],uint64_t now);
void sl_party_bridge_clear(sl_party_bridge *);
sl_result sl_party_bridge_local(sl_party_bridge *,const uint8_t *,size_t,uint64_t now);
sl_result sl_party_bridge_receive(sl_party_bridge *,const uint8_t *,size_t,uint64_t now);
sl_result sl_party_bridge_tick(sl_party_bridge *,uint64_t now,uint8_t out[SL_PARTY_SECURE_MAX],size_t *);
sl_result sl_party_bridge_delivery(sl_party_bridge *,uint8_t out[SL_PARTY_CART_WIRE]);
void sl_party_bridge_delivered(sl_party_bridge *);
#endif
