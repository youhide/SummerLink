/* Dedicated opt-in PARTY adapter. Legacy two-player wifi_lan.c is not
 * built into this profile. The existing USB owner and local START gate
 * remain unchanged. No physical board has been qualified. */
#include "wifi_lan.h"
#include "party_bridge.h"
#include "crypto_mbedtls.h"
#include "crypto_gcm_mbedtls.h"
#include "sdkconfig.h"
#if !CONFIG_SUMMERLINK_ENABLE_PARTY || CONFIG_ESP_MAIN_TASK_STACK_SIZE < 8192
#error "PARTY requires its explicit profile and at least 8192-byte main task stack"
#endif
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
enum { WIFI_READY_BIT=BIT0,WIFI_FAILED_BIT=BIT1,WIFI_IP_CHECK_BIT=BIT2, MAX_RX_PER_PUMP=8,IP_CHECK_MS=100 };
static const char *TAG="summerlink_party";
static struct {
    EventGroupHandle_t events;
    sl_party_bridge bridge;
    uint8_t secret[32],port,mask,role;
    struct in_addr peer;
    esp_netif_t *netif;
    uint16_t local_port,peer_port;
    uint64_t session,started,ip_checked;
    uint32_t bound_ip,bound_mask;
    int fd;
    bool armed,game_started,terminated,wifi_initialized,started_wifi,quiesced;
} lan={.fd=-1};
static void failed(void){
    xEventGroupClearBits(lan.events,WIFI_READY_BIT);
    xEventGroupSetBits(lan.events,WIFI_FAILED_BIT);
}
static void wifi_event(void *arg,esp_event_base_t base,int32_t id,void *data){
    (void)arg;(void)data;
    if(base==WIFI_EVENT&&id==WIFI_EVENT_STA_START){if(esp_wifi_connect()!=ESP_OK)failed();}
    else if((base==WIFI_EVENT&&id==WIFI_EVENT_STA_DISCONNECTED)||(base==IP_EVENT&&id==IP_EVENT_STA_LOST_IP))failed();
    else if(base==IP_EVENT&&id==IP_EVENT_STA_GOT_IP){
        if(!(xEventGroupGetBits(lan.events)&WIFI_FAILED_BIT))xEventGroupSetBits(lan.events,WIFI_READY_BIT|WIFI_IP_CHECK_BIT);
    }
}
bool sl_wifi_init(const sl_runtime_config *cfg){
    if(!cfg||!cfg->lan||!cfg->party||!cfg->encrypted||cfg->relay||cfg->stadium||!sl_private_ipv4(cfg->peer_ipv4)||
       !cfg->session||cfg->player>=4||cfg->party_port>=4||cfg->party_mask>15||cfg->local_port<1024||cfg->peer_port<1024)return false;
    unsigned count=0;for(unsigned p=0;p<4;p++)count+=(cfg->party_mask>>p)&1u;
    if(count<2||cfg->player>=count||!(cfg->party_mask&(1u<<cfg->party_port)))return false;
    size_t ssid_len=strnlen(cfg->ssid,sizeof cfg->ssid),pass_len=strnlen(cfg->password,sizeof cfg->password);
    if(!ssid_len||ssid_len>32||pass_len<8||pass_len>63)return false;
    lan.peer.s_addr=htonl(cfg->peer_ipv4);lan.local_port=cfg->local_port;lan.peer_port=cfg->peer_port;
    lan.role=cfg->player;lan.port=cfg->party_port;lan.mask=cfg->party_mask;lan.session=cfg->session;
    memcpy(lan.secret,cfg->secret,32);
    esp_log_level_set("wifi",ESP_LOG_NONE);esp_log_level_set("wifi_init",ESP_LOG_NONE);esp_log_level_set("esp_netif_handlers",ESP_LOG_NONE);
    lan.events=xEventGroupCreate();if(!lan.events)return false;
    lan.started=(uint64_t)esp_timer_get_time()/1000u;
    if(nvs_flash_init()!=ESP_OK||esp_netif_init()!=ESP_OK||esp_event_loop_create_default()!=ESP_OK)return false;
    lan.netif=esp_netif_create_default_wifi_sta();if(!lan.netif)return false;
    wifi_init_config_t init=WIFI_INIT_CONFIG_DEFAULT();init.nvs_enable=0;
    if(esp_wifi_init(&init)!=ESP_OK)return false;
    lan.wifi_initialized=true;
    if(esp_event_handler_register(WIFI_EVENT,ESP_EVENT_ANY_ID,wifi_event,NULL)!=ESP_OK||
       esp_event_handler_register(IP_EVENT,IP_EVENT_STA_GOT_IP,wifi_event,NULL)!=ESP_OK||
       esp_event_handler_register(IP_EVENT,IP_EVENT_STA_LOST_IP,wifi_event,NULL)!=ESP_OK)return false;
    wifi_config_t station={0};memcpy(station.sta.ssid,cfg->ssid,ssid_len);memcpy(station.sta.password,cfg->password,pass_len);
    station.sta.threshold.authmode=WIFI_AUTH_WPA2_PSK;station.sta.pmf_cfg.capable=true;
    bool configured=esp_wifi_set_storage(WIFI_STORAGE_RAM)==ESP_OK&&esp_wifi_set_mode(WIFI_MODE_STA)==ESP_OK&&
        esp_wifi_set_config(WIFI_IF_STA,&station)==ESP_OK;
    sl_secure_clear(&station,sizeof station);
    if(!configured||esp_wifi_start()!=ESP_OK)return false;
    lan.started_wifi=true;return esp_wifi_set_ps(WIFI_PS_NONE)==ESP_OK;
}
sl_wifi_status sl_wifi_status_at(uint64_t now){
    if(!lan.events||lan.terminated||now<lan.started)return SL_WIFI_FAILED;
    EventBits_t flags=xEventGroupGetBits(lan.events);
    if(flags&WIFI_FAILED_BIT)return SL_WIFI_FAILED;
    if(flags&WIFI_READY_BIT)return SL_WIFI_READY;
    return now-lan.started>=30000?SL_WIFI_FAILED:SL_WIFI_WAITING;
}
bool sl_wifi_prepare(sl_host *h){return sl_host_prepare_party(h,lan.session,2,lan.port,lan.mask)==SL_OK;}
bool sl_wifi_arm(sl_host *h,uint64_t now){
    if(lan.armed||!sl_host_game_ready(h)||sl_wifi_status_at(now)!=SL_WIFI_READY)return false;
    esp_netif_ip_info_t info;
    if(!esp_netif_is_netif_up(lan.netif)||esp_netif_get_ip_info(lan.netif,&info)!=ESP_OK)return false;
    uint32_t ip=ntohl(info.ip.addr),mask=ntohl(info.netmask.addr),peer=ntohl(lan.peer.s_addr);
    if(!sl_local_peer(ip,mask,peer))return false;
    lan.fd=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);if(lan.fd<0)return false;
    struct sockaddr_in local={.sin_family=AF_INET,.sin_port=htons(lan.local_port),.sin_addr.s_addr=info.ip.addr};
    struct sockaddr_in remote={.sin_family=AF_INET,.sin_port=htons(lan.peer_port),.sin_addr=lan.peer};
    if(fcntl(lan.fd,F_SETFL,O_NONBLOCK)<0||bind(lan.fd,(struct sockaddr*)&local,sizeof local)!=0||
        connect(lan.fd,(struct sockaddr*)&remote,sizeof remote)!=0){sl_wifi_end();return false;}
    /* Wi-Fi is active before requesting the ESP32-S3 entropy source. */
    uint8_t nonce[16];esp_fill_random(nonce,sizeof nonce);
    sl_result r=sl_party_bridge_init(&lan.bridge,&sl_mbedtls_crypto,&sl_mbedtls_gcm,lan.session,lan.role,lan.port,lan.mask,32,lan.secret,nonce,now);
    sl_secure_clear(nonce,sizeof nonce);sl_secure_clear(lan.secret,sizeof lan.secret);
    if(r!=SL_OK){sl_wifi_end();return false;}
    lan.bound_ip=ip;lan.bound_mask=mask;lan.ip_checked=now;lan.armed=true;
    ESP_LOGI(TAG,"Waiting for authenticated PARTY coordinator");return true;
}
bool sl_wifi_session_started(void){return lan.armed;}
static bool transient(int e){return e==EAGAIN||e==EWOULDBLOCK||e==ENOBUFS||e==ECONNREFUSED||e==EHOSTUNREACH||e==ENETUNREACH;}
static bool binding_current(uint64_t now){
    if(now<lan.ip_checked)return false;
    EventBits_t changed=xEventGroupGetBits(lan.events);
    if(!(changed&WIFI_IP_CHECK_BIT)&&now-lan.ip_checked<IP_CHECK_MS)return true;
    xEventGroupClearBits(lan.events,WIFI_IP_CHECK_BIT);
    esp_netif_ip_info_t info;
    if(!esp_netif_is_netif_up(lan.netif)||esp_netif_get_ip_info(lan.netif,&info)!=ESP_OK||
       !sl_local_binding_matches(lan.bound_ip,lan.bound_mask,ntohl(lan.peer.s_addr),ntohl(info.ip.addr),ntohl(info.netmask.addr)))return false;
    lan.ip_checked=now;return true;
}
bool sl_wifi_pump(sl_host *h,uint64_t now){
    if(!lan.armed||sl_wifi_status_at(now)!=SL_WIFI_READY||!binding_current(now))return false;
    uint8_t wire[SL_PARTY_SECURE_MAX+1],cart[SL_PARTY_CART_WIRE];size_t n;
    for(unsigned i=0;i<MAX_RX_PER_PUMP;i++){
        ssize_t got=recv(lan.fd,wire,sizeof wire,0);
        if(got<0){if(transient(errno))break;return false;}
        if(got>0&&sl_party_bridge_receive(&lan.bridge,wire,(size_t)got,now)==SL_BAD)return false;
    }
    if(lan.bridge.secure.ready&&!lan.game_started){
        if(sl_host_arm_party(h,lan.session,2,lan.port,lan.mask)!=SL_OK)return false;
        lan.game_started=true;ESP_LOGI(TAG,"Authenticated PARTY coordinator; original cartridge mailbox armed");
    }
    if(lan.game_started){
        for(unsigned i=0;i<2;i++){
            sl_result r=sl_host_take_party(h,cart);if(r==SL_WAIT)break;
            if(r!=SL_OK||sl_party_bridge_local(&lan.bridge,cart,sizeof cart,now)==SL_BAD)return false;
        }
    }
    if(lan.bridge.done){ESP_LOGI(TAG,"PARTY terminal state confirmed; closing session");return false;}
    sl_result r=sl_party_bridge_tick(&lan.bridge,now,wire,&n);
    if(r==SL_OK){ssize_t sent=send(lan.fd,wire,n,0);if(sent!=(ssize_t)n&&!(sent<0&&transient(errno)))return false;}
    else if(r!=SL_WAIT)return false;
    if(lan.game_started){
        r=sl_party_bridge_delivery(&lan.bridge,cart);
        if(r==SL_OK){
            r=sl_host_queue_party(h,cart);
            if(r==SL_OK)sl_party_bridge_delivered(&lan.bridge);
            else if(r!=SL_WAIT)return false;
        }else if(r!=SL_WAIT)return false;
    }
    return true;
}
void sl_wifi_end(void){
    lan.terminated=true;lan.armed=lan.game_started=false;sl_party_bridge_clear(&lan.bridge);sl_secure_clear(lan.secret,sizeof lan.secret);
}
void sl_wifi_quiesce(void){
    if(!lan.terminated||lan.quiesced)return;
    lan.quiesced=true;
    if(lan.fd>=0){close(lan.fd);lan.fd=-1;}
    if(lan.started_wifi){(void)esp_wifi_disconnect();(void)esp_wifi_stop();lan.started_wifi=false;}
    if(lan.wifi_initialized){(void)esp_wifi_deinit();lan.wifi_initialized=false;}
    sl_party_bridge_clear(&lan.bridge);sl_secure_clear(lan.secret,sizeof lan.secret);
    lan.session=0;lan.peer.s_addr=0;lan.local_port=lan.peer_port=0;lan.bound_ip=lan.bound_mask=0;
}
