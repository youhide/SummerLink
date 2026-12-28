#ifndef SUMMERLINK_PROVISION_H
#define SUMMERLINK_PROVISION_H
#include "summerlink.h"

/* RAM-only runtime configuration. No credential is a build setting. */
typedef struct {
    bool lan,relay,encrypted,stadium,party;
    char ssid[33],password[64];
    uint32_t peer_ipv4; /* Host-order numeric IPv4 address. */
    uint16_t local_port,peer_port;
    uint8_t player,party_port,party_mask;
    uint64_t session;
    uint8_t secret[32],relay_secret[32];
    char room[17];
} sl_runtime_config;
typedef enum {
    SL_SETUP_MODE,SL_SETUP_SSID,SL_SETUP_PASSWORD,SL_SETUP_PEER,SL_SETUP_LOCAL_PORT,
    SL_SETUP_PEER_PORT,SL_SETUP_PLAYER,SL_SETUP_PARTY_PORT,SL_SETUP_PARTY_MASK,SL_SETUP_SESSION,SL_SETUP_SECRET,SL_SETUP_ROOM,SL_SETUP_RELAY_SECRET,SL_SETUP_CONFIRM,
    SL_SETUP_READY,SL_SETUP_ABORTED,SL_SETUP_CONSUMED
} sl_setup_field;
typedef enum {
    SL_SETUP_NONE,SL_SETUP_ADVANCE,SL_SETUP_INVALID,SL_SETUP_RESTART,
    SL_SETUP_AUTHORIZED,SL_SETUP_ABORT
} sl_setup_event;
typedef struct {
    sl_runtime_config config;
    sl_setup_field field;
    uint64_t deadline,last_time;
    uint8_t line[65];
    size_t used;
    bool invalid,skip_lf,lan,relay_enabled,encrypted_enabled,stadium_enabled,stadium_relay_enabled,party_enabled;
} sl_setup;
void sl_secure_clear(void *,size_t);
void sl_setup_init(sl_setup *,bool lan,uint64_t now_ms);
void sl_setup_init_stadium(sl_setup *,bool lan,uint64_t now_ms);
void sl_setup_init_party(sl_setup *,bool lan,uint64_t now_ms);
void sl_setup_init_stadium_relay(sl_setup *,bool lan,uint64_t now_ms);
void sl_setup_init_mode(sl_setup *,bool lan,bool relay_enabled,uint64_t now_ms);
/* Encrypted-only build refuses all legacy transport selections. */
void sl_setup_init_features(sl_setup *,bool lan,bool relay_enabled,bool encrypted_enabled,uint64_t now_ms);
sl_setup_event sl_setup_feed(sl_setup *,uint8_t byte,uint64_t now_ms);
sl_setup_event sl_setup_tick(sl_setup *,uint64_t now_ms);
bool sl_setup_take(sl_setup *,sl_runtime_config *);
void sl_setup_cancel(sl_setup *);
bool sl_private_ipv4(uint32_t);
/* Require a different unicast host on the local private subnet. */
bool sl_local_peer(uint32_t local,uint32_t mask,uint32_t peer);
/* A live socket must retain the exact initially authorized interface address and prefix. */
bool sl_local_binding_matches(uint32_t bound_ip,uint32_t bound_mask,uint32_t peer,
                             uint32_t current_ip,uint32_t current_mask);
#endif
