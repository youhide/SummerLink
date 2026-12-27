#include "wifi_lan.h"
#include "lan.h"
#include "sdkconfig.h"

#if CONFIG_SUMMERLINK_ENABLE_LAN
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "lwip/inet.h"
#include "lwip/sockets.h"

enum { WIFI_READY_BIT=BIT0, WIFI_FAILED_BIT=BIT1, MAX_RX_PER_PUMP=8 };
static const char *TAG="summerlink_lan";
static struct {
    EventGroupHandle_t events;
    sl_lan router;
    struct in_addr peer;
    uint64_t started;
    int fd;
    bool armed,terminated;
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
            xEventGroupSetBits(lan.events,WIFI_READY_BIT);
    }
}
bool sl_wifi_init(void) {
    const char *ssid=CONFIG_SUMMERLINK_WIFI_SSID,*pass=CONFIG_SUMMERLINK_WIFI_PASSWORD;
    size_t ssid_len=strlen(ssid),pass_len=strlen(pass);
    if(!ssid_len || ssid_len>32 || pass_len<8 || pass_len>63 ||
       inet_pton(AF_INET,CONFIG_SUMMERLINK_PEER_IPV4,&lan.peer)!=1) {
        ESP_LOGE(TAG,"Configure a WPA2 SSID/password and numeric peer IPv4 address");
        return false;
    }
    uint32_t ip=ntohl(lan.peer.s_addr);
    unsigned first=ip>>24;
    if(!first || first==127 || first>=224 || (ip&0xffu)==255) {
        ESP_LOGE(TAG,"Peer must be a unicast LAN IPv4 address"); return false;
    }
    lan.events=xEventGroupCreate();
    if(!lan.events) return false;
    lan.started=(uint64_t)esp_timer_get_time()/1000u;
    /* Never erase an existing partition automatically. Credentials are RAM-only. */
    if(nvs_flash_init()!=ESP_OK || esp_netif_init()!=ESP_OK ||
       esp_event_loop_create_default()!=ESP_OK || !esp_netif_create_default_wifi_sta())
        return false;
    wifi_init_config_t init=WIFI_INIT_CONFIG_DEFAULT();
    if(esp_wifi_init(&init)!=ESP_OK ||
       esp_event_handler_register(WIFI_EVENT,ESP_EVENT_ANY_ID,wifi_event,NULL)!=ESP_OK ||
       esp_event_handler_register(IP_EVENT,IP_EVENT_STA_GOT_IP,wifi_event,NULL)!=ESP_OK ||
       esp_event_handler_register(IP_EVENT,IP_EVENT_STA_LOST_IP,wifi_event,NULL)!=ESP_OK)
        return false;
    wifi_config_t station={0};
    memcpy(station.sta.ssid,ssid,ssid_len); memcpy(station.sta.password,pass,pass_len);
    station.sta.threshold.authmode=WIFI_AUTH_WPA2_PSK;
    station.sta.pmf_cfg.capable=true;
    if(esp_wifi_set_storage(WIFI_STORAGE_RAM)!=ESP_OK ||
       esp_wifi_set_mode(WIFI_MODE_STA)!=ESP_OK ||
       esp_wifi_set_config(WIFI_IF_STA,&station)!=ESP_OK ||
       esp_wifi_start()!=ESP_OK || esp_wifi_set_ps(WIFI_PS_NONE)!=ESP_OK) return false;
    return true;
}
sl_wifi_status sl_wifi_status_at(uint64_t now) {
    if(!lan.events || lan.terminated || now<lan.started) return SL_WIFI_FAILED;
    EventBits_t flags=xEventGroupGetBits(lan.events);
    if(flags&WIFI_FAILED_BIT) return SL_WIFI_FAILED;
    if(flags&WIFI_READY_BIT) return SL_WIFI_READY;
    if(now-lan.started>=30000) return SL_WIFI_FAILED;
    return SL_WIFI_WAITING;
}
bool sl_wifi_arm(sl_host *h,uint64_t now) {
    if(lan.armed || sl_wifi_status_at(now)!=SL_WIFI_READY) return false;
    lan.fd=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
    if(lan.fd<0) return false;
    struct sockaddr_in local={.sin_family=AF_INET,.sin_port=htons(CONFIG_SUMMERLINK_LOCAL_PORT),
                              .sin_addr.s_addr=htonl(INADDR_ANY)};
    struct sockaddr_in remote={.sin_family=AF_INET,.sin_port=htons(CONFIG_SUMMERLINK_PEER_PORT),
                               .sin_addr=lan.peer};
    if(fcntl(lan.fd,F_SETFL,O_NONBLOCK)<0 ||
       bind(lan.fd,(struct sockaddr *)&local,sizeof local)!=0 ||
       connect(lan.fd,(struct sockaddr *)&remote,sizeof remote)!=0 ||
       sl_lan_init(&lan.router,CONFIG_SUMMERLINK_SESSION,CONFIG_SUMMERLINK_PLAYER,now)!=SL_OK ||
       sl_host_arm_game(h,CONFIG_SUMMERLINK_SESSION,2,CONFIG_SUMMERLINK_PLAYER)!=SL_OK) {
        sl_wifi_end();return false;
    }
    lan.armed=true;
    ESP_LOGI(TAG,"Trusted-LAN session armed for player %u",(unsigned)CONFIG_SUMMERLINK_PLAYER);
    return true;
}
static bool transient_datagram_error(int e) {
    return e==EAGAIN || e==EWOULDBLOCK || e==ENOBUFS || e==ECONNREFUSED ||
           e==EHOSTUNREACH || e==ENETUNREACH;
}
bool sl_wifi_pump(sl_host *h,uint64_t now) {
    if(!lan.armed || sl_wifi_status_at(now)!=SL_WIFI_READY ||
       sl_lan_expired(&lan.router,now,15000)) return false;
    /* Controller datagrams are redundant. Nonblocking transmit backpressure
       can drop a packet, but never turns it into a raw cartridge command. */
    uint8_t packet[SL_UDP_MAX+1];size_t n;
    sl_result r=sl_host_take_input(h,packet,&n);
    if(r==SL_OK) {
        ssize_t sent=send(lan.fd,packet,n,0);
        if(sent!=(ssize_t)n && !(sent<0 && transient_datagram_error(errno)))
            return false;
    } else if(r!=SL_WAIT) return false;
    for(unsigned i=0;i<MAX_RX_PER_PUMP;i++) {
        ssize_t got=recv(lan.fd,packet,sizeof packet,0);
        if(got<0) {
            if(transient_datagram_error(errno)) break;
            return false;
        }
        if(got==0 || got>SL_UDP_MAX) continue;
        r=sl_lan_receive(&lan.router,packet,(size_t)got,now);
        if(r==SL_CONFLICT || lan.router.failed) return false;
        /* Malformed, stale-session, stale-frame and implausible-future
           traffic from the configured peer is ignored. */
    }
    r=sl_lan_next(&lan.router,now,100,packet,&n);
    if(r==SL_OK) {
        r=sl_host_queue_app(h,packet,n);
        if(r==SL_OK) sl_lan_sent(&lan.router,now);
        else if(r!=SL_WAIT) return false;
    } else if(r!=SL_WAIT) return false;
    return true;
}
void sl_wifi_end(void) {
    if(lan.fd>=0) {close(lan.fd);lan.fd=-1;lan.terminated=true;}
    if(lan.armed) lan.terminated=true;
    lan.armed=false;
}
#else
bool sl_wifi_init(void) {return false;}
sl_wifi_status sl_wifi_status_at(uint64_t now) {(void)now;return SL_WIFI_FAILED;}
bool sl_wifi_arm(sl_host *h,uint64_t now) {(void)h;(void)now;return false;}
bool sl_wifi_pump(sl_host *h,uint64_t now) {(void)h;(void)now;return false;}
void sl_wifi_end(void) {}
#endif
