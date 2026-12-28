#include "local_setup.h"
#include "sdkconfig.h"
#include <stdio.h>
#include "driver/uart.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"

static bool uart_ready;
void sl_local_stop(void) {
    if(!uart_ready)return;
    (void)uart_flush_input(UART_NUM_0);
    (void)uart_driver_delete(UART_NUM_0);
    uart_ready=false;
}
bool sl_local_abort_requested(void) {
    if(!uart_ready)return true;
    for(unsigned i=0;i<32;i++) {
        uint8_t byte=0;int got=uart_read_bytes(UART_NUM_0,&byte,1,0);
        bool abort=got<0 || (got==1 && (byte==3 || byte==4));
        sl_secure_clear(&byte,sizeof byte);
        if(abort)return true;
        if(!got)break;
    }
    return false;
}
static void prompt(sl_setup_field field,bool lan) {
    /* Fixed text only: never format a user-supplied field into the console. */
    switch(field) {
    case SL_SETUP_MODE:
#if CONFIG_SUMMERLINK_ENABLE_PARTY
        printf("Transport PARTY only: ");
#elif CONFIG_SUMMERLINK_ENABLE_STADIUM_RELAY
        printf("Transport STADIUM_RELAY only: ");
#elif CONFIG_SUMMERLINK_ENABLE_STADIUM_SEMANTIC
        printf("Transport STADIUM only: ");
#elif CONFIG_SUMMERLINK_ENABLE_ENCRYPTED_RELAY
        printf("Transport RELAY_ENCRYPTED only: ");
#else
        printf("Transport DIRECT or RELAY: ");
#endif
        break;
    case SL_SETUP_SSID:printf("Wi-Fi SSID: ");break;
    case SL_SETUP_PASSWORD:printf("WPA2 passphrase (not echoed): ");break;
    case SL_SETUP_PEER:printf("Peer or regional private IPv4: ");break;
    case SL_SETUP_LOCAL_PORT:printf("Local UDP port [42464]: ");break;
    case SL_SETUP_PEER_PORT:printf("Peer or regional UDP port [42464]: ");break;
    case SL_SETUP_PLAYER:
#if CONFIG_SUMMERLINK_ENABLE_PARTY
        printf("Participant role 0 to 3: ");
#else
        printf("Local player 0 or 1: ");
#endif
        break;
    case SL_SETUP_PARTY_PORT:printf("Owned physical controller port 0 to 3: ");break;
    case SL_SETUP_PARTY_MASK:printf("Active controller mask (decimal, 3 to 15): ");break;
    case SL_SETUP_SESSION:printf("Fresh nonzero game session (hex): ");break;
    case SL_SETUP_SECRET:
#if CONFIG_SUMMERLINK_ENABLE_PARTY
        printf("Independent PARTY role key (64 hex digits; not echoed): ");
#else
        printf("Fresh shared session key (64 hex digits; not echoed): ");
#endif
        break;
    case SL_SETUP_ROOM:printf("Regional room identifier: ");break;
    case SL_SETUP_RELAY_SECRET:printf("Separate regional role key (64 hex digits; not echoed): ");break;
    case SL_SETUP_CONFIRM:
        printf(lan?"Authorize local Wi-Fi and cartridge host session? ":"Authorize read-only cartridge host probe? ");
        printf("Type START, RESTART or ABORT: ");break;
    default:break;
    }
    fflush(stdout);
}
bool sl_local_setup(bool enable_lan,sl_runtime_config *result) {
    sl_secure_clear(result,sizeof *result);
    const uart_config_t uart_cfg={
        .baud_rate=115200,.data_bits=UART_DATA_8_BITS,.parity=UART_PARITY_DISABLE,
        .stop_bits=UART_STOP_BITS_1,.flow_ctrl=UART_HW_FLOWCTRL_DISABLE,
        .source_clk=UART_SCLK_DEFAULT
    };
    /* UART0 is deliberately separate from the native USB OTG PHY. The exact
       board's USB-UART bridge and power routing must still be verified. */
    if(uart_param_config(UART_NUM_0,&uart_cfg)!=ESP_OK ||
       uart_driver_install(UART_NUM_0,256,0,0,NULL,0)!=ESP_OK) {
        printf("Local UART setup unavailable; USB and LAN remain stopped.\n");
        return false;
    }
    uart_ready=true;
    (void)uart_flush_input(UART_NUM_0);
    sl_setup setup;
#if CONFIG_SUMMERLINK_ENABLE_PARTY
    sl_setup_init_party(&setup,enable_lan,(uint64_t)esp_timer_get_time()/1000u);
#elif CONFIG_SUMMERLINK_ENABLE_STADIUM_RELAY
    sl_setup_init_stadium_relay(&setup,enable_lan,(uint64_t)esp_timer_get_time()/1000u);
#elif CONFIG_SUMMERLINK_ENABLE_STADIUM_SEMANTIC
    sl_setup_init_stadium(&setup,enable_lan,(uint64_t)esp_timer_get_time()/1000u);
#elif CONFIG_SUMMERLINK_ENABLE_ENCRYPTED_RELAY
    sl_setup_init_features(&setup,enable_lan,true,true,(uint64_t)esp_timer_get_time()/1000u);
#elif CONFIG_SUMMERLINK_ENABLE_RELAY
    sl_setup_init_mode(&setup,enable_lan,true,(uint64_t)esp_timer_get_time()/1000u);
#else
    sl_setup_init(&setup,enable_lan,(uint64_t)esp_timer_get_time()/1000u);
#endif
    printf("\nSummerLink " SL_PROTOCOL_LABEL " local setup (UART0, 115200 8N1).\n"
           "Turn off terminal local echo. Input is never echoed by this firmware.\n"
           "Control-C aborts; timeout is five minutes. No hardware host starts until START.\n");
    prompt(setup.field,enable_lan);
    bool ready=false;
    for(;;) {
        uint8_t byte=0;
        int got=uart_read_bytes(UART_NUM_0,&byte,1,pdMS_TO_TICKS(100));
        uint64_t now=(uint64_t)esp_timer_get_time()/1000u;
        sl_setup_event event=got==1?sl_setup_feed(&setup,byte,now):sl_setup_tick(&setup,now);
        sl_secure_clear(&byte,sizeof byte);
        if(got<0){sl_setup_cancel(&setup);break;}
        if(event==SL_SETUP_AUTHORIZED){ready=sl_setup_take(&setup,result);break;}
        if(event==SL_SETUP_ABORT)break;
        if(event==SL_SETUP_INVALID)printf("\nInvalid field; try again.\n");
        else if(event==SL_SETUP_ADVANCE || event==SL_SETUP_RESTART)printf("\n");
        if(event==SL_SETUP_INVALID || event==SL_SETUP_ADVANCE || event==SL_SETUP_RESTART)
            prompt(setup.field,enable_lan);
    }
    sl_setup_cancel(&setup);sl_secure_clear(&setup,sizeof setup);
    (void)uart_flush_input(UART_NUM_0);
    /* Keep only the bounded abort listener active; no new configuration after START. */
    if(ready)printf("\nLocal start authorized. Credentials are RAM-only. Control-C stops the session.\n");
    else {sl_local_stop();sl_secure_clear(result,sizeof *result);printf("\nSetup canceled or expired. Reboot for a new setup.\n");}
    fflush(stdout);return ready;
}
