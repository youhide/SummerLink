#ifndef SUMMERLINK_WIFI_LAN_H
#define SUMMERLINK_WIFI_LAN_H
#include "host.h"

/* Single-network-session ESP-IDF adapter; called from the USB client task.
   Wi-Fi event callbacks only notify link state through an event group. */
typedef enum { SL_WIFI_WAITING, SL_WIFI_READY, SL_WIFI_FAILED } sl_wifi_status;
bool sl_wifi_init(void);
sl_wifi_status sl_wifi_status_at(uint64_t now);
bool sl_wifi_arm(sl_host *,uint64_t now);
bool sl_wifi_pump(sl_host *,uint64_t now);
void sl_wifi_end(void);
#endif
