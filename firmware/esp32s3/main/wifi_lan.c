#include "wifi_lan.h"
#include "lan.h"
#include "auth.h"
#include "relay.h"
#include "crypto_mbedtls.h"
#include "sdkconfig.h"

#if CONFIG_SUMMERLINK_ENABLE_LAN
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "lwip/inet.h"
#include "lwip/sockets.h"

enum { WIFI_READY_BIT=BIT0, WIFI_FAILED_BIT=BIT1, WIFI_IP_CHECK_BIT=BIT2, MAX_RX_PER_PUMP=8, IP_CHECK_MS=100 };
static const char *TAG="summerlink_lan";
static struct {
    EventGroupHandle_t events;
    sl_lan router;
    sl_auth auth;
    sl_relay relay;
    uint8_t secret[SL_AUTH_KEY],relay_secret[SL_AUTH_KEY];
    char room[17];
    bool relay_mode;
    struct in_addr peer;
    esp_netif_t *netif;
    uint16_t local_port,peer_port;
    unsigned player;
    uint64_t session;
    uint64_t started,ip_checked;
    uint32_t bound_ip,bound_mask;
    int fd;
    bool armed,game_started,terminated,wifi_initialized,started_wifi,quiesced;
} lan={.fd=-1};

static void failed(void) {
    xEventGroupClearBits(lan.events,WIFI_READY_BIT);
    xEventGroupSetBits(lan.events,WIFI_FAILED_BIT);
}
static void wifi_event(void *arg,esp_event_base_t base,int32_t id,void *data) {
    (void)arg; (void)data;
    if(base==WIFI_EVENT && id==WIFI_EVENT_STA_START) {
        if(esp_wifi_connect()!=ESP_OK) failed();
    } else if((base==WIFI_EVENT && id==WIFI_EVENT_STA_DISCONNECTED) ||
              (base==IP_EVENT && id==IP_EVENT_STA_LOST_IP)) {
        /* Once a link fails, explicit session setup is required again. */
        failed();
    } else if(base==IP_EVENT && id==IP_EVENT_STA_GOT_IP) {
        if(!(xEventGroupGetBits(lan.events)&WIFI_FAILED_BIT))
            xEventGroupSetBits(lan.events,WIFI_READY_BIT|WIFI_IP_CHECK_BIT);
    }
}
bool sl_wifi_init(const sl_runtime_config *cfg) {
    if(!cfg || !cfg->lan || !sl_private_ipv4(cfg->peer_ipv4) ||
       cfg->player>1 || !cfg->session || cfg->local_port<1024 || cfg->peer_port<1024)
        return false;
#if CONFIG_SUMMERLINK_ENABLE_RELAY
    if(cfg->relay&&(!sl_relay_room(cfg->room)||!memcmp(cfg->secret,cfg->relay_secret,32)))return false;
#else
    if(cfg->relay)return false;
#endif
    lan.relay_mode=cfg->relay;
    if(cfg->relay){memcpy(lan.relay_secret,cfg->relay_secret,32);memcpy(lan.room,cfg->room,sizeof lan.room);}
    size_t ssid_len=strnlen(cfg->ssid,sizeof cfg->ssid),pass_len=strnlen(cfg->password,sizeof cfg->password);
    if(!ssid_len || ssid_len>32 || pass_len<8 || pass_len>63)return false;
    lan.peer.s_addr=htonl(cfg->peer_ipv4);
    lan.local_port=cfg->local_port;lan.peer_port=cfg->peer_port;lan.player=cfg->player;lan.session=cfg->session;
    memcpy(lan.secret,cfg->secret,sizeof lan.secret);
    /* Do not print user fields; disable verbose Wi-Fi/network diagnostics. */
    esp_log_level_set("wifi",ESP_LOG_NONE);
    esp_log_level_set("wifi_init",ESP_LOG_NONE);
    esp_log_level_set("esp_netif_handlers",ESP_LOG_NONE);
    lan.events=xEventGroupCreate();
    if(!lan.events) return false;
    lan.started=(uint64_t)esp_timer_get_time()/1000u;
    /* Never erase an existing partition automatically. Credentials are RAM-only. */
    if(nvs_flash_init()!=ESP_OK || esp_netif_init()!=ESP_OK ||
       esp_event_loop_create_default()!=ESP_OK)return false;
    lan.netif=esp_netif_create_default_wifi_sta();if(!lan.netif)return false;
    wifi_init_config_t init=WIFI_INIT_CONFIG_DEFAULT();
    init.nvs_enable=0; /* Prevent Wi-Fi station configuration persistence. */
    if(esp_wifi_init(&init)!=ESP_OK)return false;
    lan.wifi_initialized=true;
    if(esp_event_handler_register(WIFI_EVENT,ESP_EVENT_ANY_ID,wifi_event,NULL)!=ESP_OK ||
       esp_event_handler_register(IP_EVENT,IP_EVENT_STA_GOT_IP,wifi_event,NULL)!=ESP_OK ||
       esp_event_handler_register(IP_EVENT,IP_EVENT_STA_LOST_IP,wifi_event,NULL)!=ESP_OK)
        return false;
    wifi_config_t station={0};
    memcpy(station.sta.ssid,cfg->ssid,ssid_len); memcpy(station.sta.password,cfg->password,pass_len);
    station.sta.threshold.authmode=WIFI_AUTH_WPA2_PSK;
    station.sta.pmf_cfg.capable=true;
    bool configured=esp_wifi_set_storage(WIFI_STORAGE_RAM)==ESP_OK &&
       esp_wifi_set_mode(WIFI_MODE_STA)==ESP_OK &&
       esp_wifi_set_config(WIFI_IF_STA,&station)==ESP_OK;
    sl_secure_clear(&station,sizeof station);
    if(!configured || esp_wifi_start()!=ESP_OK)return false;
    lan.started_wifi=true;
    return esp_wifi_set_ps(WIFI_PS_NONE)==ESP_OK;
}
sl_wifi_status sl_wifi_status_at(uint64_t now) {
    if(!lan.events || lan.terminated || now<lan.started) return SL_WIFI_FAILED;
    EventBits_t flags=xEventGroupGetBits(lan.events);
    if(flags&WIFI_FAILED_BIT) return SL_WIFI_FAILED;
    if(flags&WIFI_READY_BIT) return SL_WIFI_READY;
    if(now-lan.started>=30000) return SL_WIFI_FAILED;
    return SL_WIFI_WAITING;
}
bool sl_wifi_prepare(sl_host *h) {
    return sl_host_prepare_game(h,lan.session,2,lan.player)==SL_OK;
}
bool sl_wifi_arm(sl_host *h,uint64_t now) {
    if(lan.armed || !sl_host_game_ready(h) || sl_wifi_status_at(now)!=SL_WIFI_READY) return false;
    /* Only a directly connected private subnet peer is permitted. */
    esp_netif_ip_info_t info;
    if(!esp_netif_is_netif_up(lan.netif) || esp_netif_get_ip_info(lan.netif,&info)!=ESP_OK)return false;
    uint32_t local_ip=ntohl(info.ip.addr),peer_ip=ntohl(lan.peer.s_addr),mask=ntohl(info.netmask.addr);
    if(!sl_local_peer(local_ip,mask,peer_ip)) {
        ESP_LOGE(TAG,"Peer must be a different host on the directly connected private IPv4 subnet");return false;
    }
    lan.fd=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
    if(lan.fd<0) return false;
    struct sockaddr_in local={.sin_family=AF_INET,.sin_port=htons(lan.local_port),
                              .sin_addr.s_addr=info.ip.addr};
    struct sockaddr_in remote={.sin_family=AF_INET,.sin_port=htons(lan.peer_port),
                               .sin_addr=lan.peer};
    if(fcntl(lan.fd,F_SETFL,O_NONBLOCK)<0 ||
       bind(lan.fd,(struct sockaddr *)&local,sizeof local)!=0 ||
       connect(lan.fd,(struct sockaddr *)&remote,sizeof remote)!=0) {
        sl_wifi_end();return false;
    }
    /* Wi-Fi is already active, providing the documented ESP32-S3 RNG entropy
       source. Fresh challenges bind the HMAC handshake to this runtime. */
    uint8_t challenge[SL_AUTH_NONCE];esp_fill_random(challenge,sizeof challenge);
    sl_result result=sl_auth_init(&lan.auth,&sl_mbedtls_crypto,lan.session,lan.player,lan.secret,challenge,now);
    sl_secure_clear(challenge,sizeof challenge);sl_secure_clear(lan.secret,sizeof lan.secret);
    if(result==SL_OK&&lan.relay_mode){
        esp_fill_random(challenge,sizeof challenge);
        result=sl_relay_init(&lan.relay,&sl_mbedtls_crypto,lan.room,lan.session,lan.player,lan.relay_secret,challenge,now);
        sl_secure_clear(challenge,sizeof challenge);
    }
    sl_secure_clear(lan.relay_secret,sizeof lan.relay_secret);
    if(result!=SL_OK){sl_wifi_end();return false;}
    lan.bound_ip=local_ip;lan.bound_mask=mask;lan.ip_checked=now;
    lan.armed=true;
    ESP_LOGI(TAG,"%s",lan.relay_mode?"Waiting for authenticated regional admission":"Waiting for authenticated LAN peer");
    return true;
}
static bool transient_datagram_error(int e) {
    return e==EAGAIN || e==EWOULDBLOCK || e==ENOBUFS || e==ECONNREFUSED ||
           e==EHOSTUNREACH || e==ENETUNREACH;
}
bool sl_wifi_session_started(void) {return lan.armed;}
static bool send_packet(const uint8_t *p,size_t n) {
    ssize_t sent=send(lan.fd,p,n,0);
    return sent==(ssize_t)n || (sent<0 && transient_datagram_error(errno));
}
static bool send_game_packet(uint64_t now,const uint8_t *p,size_t n){
    if(!lan.relay_mode)return send_packet(p,n);
    uint8_t outer[SL_RELAY_MAX];size_t len=0;
    return sl_relay_send(&lan.relay,now,p,n,outer,&len)==SL_OK&&send_packet(outer,len);
}
static bool start_game(sl_host *h,uint64_t now) {
    if(!lan.auth.established || lan.game_started)return true;
    if(sl_lan_init(&lan.router,lan.session,lan.player,now)!=SL_OK ||
       sl_host_arm_game(h,lan.session,2,lan.player)!=SL_OK)return false;
    lan.game_started=true;
    ESP_LOGI(TAG,"Authenticated LAN peer confirmed; cooperative input armed");
    return true;
}
/* Recheck every DHCP IP notification and periodically if no event arrived.
 * Clear before reading so a concurrent notification remains pending. */
static bool binding_current(uint64_t now) {
    if(now<lan.ip_checked)return false;
    EventBits_t changed=xEventGroupGetBits(lan.events);
    if(!(changed&WIFI_IP_CHECK_BIT) && now-lan.ip_checked<IP_CHECK_MS)return true;
    xEventGroupClearBits(lan.events,WIFI_IP_CHECK_BIT);
    esp_netif_ip_info_t info;
    if(!esp_netif_is_netif_up(lan.netif) || esp_netif_get_ip_info(lan.netif,&info)!=ESP_OK ||
       !sl_local_binding_matches(lan.bound_ip,lan.bound_mask,ntohl(lan.peer.s_addr),
                                 ntohl(info.ip.addr),ntohl(info.netmask.addr))) {
        ESP_LOGW(TAG,"LAN interface binding changed; session stopped");
        return false;
    }
    lan.ip_checked=now;
    return true;
}
bool sl_wifi_pump(sl_host *h,uint64_t now) {
    if(!lan.armed || sl_wifi_status_at(now)!=SL_WIFI_READY || !binding_current(now) ||
       sl_auth_expired(&lan.auth,now,60000,5000))return false;
    if(lan.game_started && sl_lan_expired(&lan.router,now,15000))return false;
    uint8_t wire[SL_RELAY_MAX+1],inner[SL_AUTH_MAX],input[SL_UDP_MAX];size_t n;
    if(lan.relay_mode){
        sl_result tick=sl_relay_tick(&lan.relay,now,wire,&n);
        if(tick==SL_OK){if(!send_packet(wire,n))return false;}
        else if(tick!=SL_WAIT)return false;
    }
    /* Every inbound game window is authenticated and replay-checked before
       its contents can enter the bounded SC64 application relay. */
    for(unsigned i=0;i<MAX_RX_PER_PUMP;i++) {
        ssize_t got=recv(lan.fd,wire,sizeof wire,0);
        if(got<0) {
            if(transient_datagram_error(errno))break;
            return false;
        }
        if(got==0)continue;
        const uint8_t *game=wire;size_t game_len=(size_t)got;
        if(lan.relay_mode){
            sl_result outer=sl_relay_receive(&lan.relay,now,wire,(size_t)got,inner,&game_len);
            if(lan.relay.phase==SL_RELAY_FAILED)return false;
            if(outer!=SL_OK)continue;
            game=inner;
        }else if(got>SL_AUTH_MAX)continue;
        sl_result r=sl_auth_receive(&lan.auth,now,game,game_len,input,&n);
        if(lan.auth.failed)return false;
        if(!start_game(h,now))return false;
        if(r==SL_OK) {
            if(!lan.game_started)return false;
            r=sl_lan_receive(&lan.router,input,n,now);
            if(r==SL_CONFLICT || lan.router.failed)return false;
        }
    }
    /* Proof/hello responses take precedence over data. Lost control packets
       are retried through fresh periodic HELLOs, not by accepting old data. */
    if(lan.relay_mode&&lan.relay.phase!=SL_RELAY_READY)return true;
    sl_result r=sl_auth_control(&lan.auth,now,wire,&n);
    if(r==SL_OK) {if(!send_game_packet(now,wire,n))return false;}
    else if(r!=SL_WAIT)return false;
    if(!lan.game_started)return true;
    r=sl_host_take_input(h,input,&n);
    if(r==SL_OK) {
        size_t sealed;
        if(sl_auth_input(&lan.auth,now,input,n,wire,&sealed)!=SL_OK || !send_game_packet(now,wire,sealed))return false;
    } else if(r!=SL_WAIT)return false;
    r=sl_lan_next(&lan.router,now,100,input,&n);
    if(r==SL_OK) {
        r=sl_host_queue_app(h,input,n);
        if(r==SL_OK)sl_lan_sent(&lan.router,now);
        else if(r!=SL_WAIT)return false;
    } else if(r!=SL_WAIT)return false;
    return true;
}
void sl_wifi_end(void) {
    /* Callback-safe state change; socket/driver shutdown happens in the owner task. */
    lan.terminated=true;
    lan.armed=false;lan.game_started=false;
    sl_auth_clear(&lan.auth);sl_secure_clear(lan.secret,sizeof lan.secret);
    sl_relay_clear(&lan.relay);sl_secure_clear(lan.relay_secret,sizeof lan.relay_secret);sl_secure_clear(lan.room,sizeof lan.room);
}
void sl_wifi_quiesce(void) {
    if(!lan.terminated || lan.quiesced)return;
    lan.quiesced=true;
    if(lan.fd>=0){close(lan.fd);lan.fd=-1;}
    if(lan.started_wifi){(void)esp_wifi_disconnect();(void)esp_wifi_stop();lan.started_wifi=false;}
    if(lan.wifi_initialized){(void)esp_wifi_deinit();lan.wifi_initialized=false;}
    sl_secure_clear(&lan.router,sizeof lan.router);
    sl_auth_clear(&lan.auth);sl_secure_clear(lan.secret,sizeof lan.secret);
    sl_relay_clear(&lan.relay);sl_secure_clear(lan.relay_secret,sizeof lan.relay_secret);sl_secure_clear(lan.room,sizeof lan.room);
    lan.session=0;lan.peer.s_addr=0;lan.local_port=lan.peer_port=0;
    lan.bound_ip=lan.bound_mask=0;lan.ip_checked=0;
}
#else
bool sl_wifi_init(const sl_runtime_config *cfg) {(void)cfg;return false;}
bool sl_wifi_prepare(sl_host *h) {(void)h;return false;}
sl_wifi_status sl_wifi_status_at(uint64_t now) {(void)now;return SL_WIFI_FAILED;}
bool sl_wifi_arm(sl_host *h,uint64_t now) {(void)h;(void)now;return false;}
bool sl_wifi_session_started(void) {return false;}
bool sl_wifi_pump(sl_host *h,uint64_t now) {(void)h;(void)now;return false;}
void sl_wifi_end(void) {}
void sl_wifi_quiesce(void) {}
#endif
