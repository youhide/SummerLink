#include "sdkconfig.h"
#include <string.h>
#include <inttypes.h>
#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_intr_alloc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "usb/usb_host.h"
#include "host.h"
#include "usb_gate.h"
#include "wifi_lan.h"
#include "local_setup.h"

static const char *TAG="summerlink";
typedef struct {
    sl_host host;
    sl_usb_gate gate;
    usb_host_client_handle_t client;
    usb_device_handle_t device;
    usb_transfer_t *control,*in,*out;
    uint64_t ctrl_token, out_token, epoch;
    bool control_busy,in_busy,out_busy,claimed,closing,reported,drain_started,stopped,root_disabled;
    uint8_t pending_address;
} bridge;
static bridge b;
static uint64_t now_ms(void) { return (uint64_t)esp_timer_get_time()/1000u; }
static void le16(uint8_t *p,uint16_t v) { p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); }

static void close_path(bridge *s) {
    if(!s->closing) {
        s->stopped=true;s->pending_address=0;
        sl_wifi_end();
        sl_host_detach(&s->host);
        s->closing=true;
        ESP_LOGW(TAG,"USB path closed; no automatic replay. Reboot for new setup.");
    }
}
static void control_done(usb_transfer_t *t) {
    bridge *s=t->context;
    s->control_busy=false;
    if(s->closing) return;
    bool ok=t->status==USB_TRANSFER_STATUS_COMPLETED && t->actual_num_bytes>=8 &&
        t->actual_num_bytes<=t->num_bytes;
    size_t n=ok?(size_t)t->actual_num_bytes-8:0;
    sl_result r=sl_host_control_done(&s->host,s->epoch,s->ctrl_token,now_ms(),ok,t->data_buffer+8,n);
    if(r==SL_BAD) close_path(s);
}
static void bulk_in_done(usb_transfer_t *t) {
    bridge *s=t->context; s->in_busy=false;
    if(s->closing) return;
    if(t->status!=USB_TRANSFER_STATUS_COMPLETED || t->actual_num_bytes<0 ||
       t->actual_num_bytes>t->num_bytes ||
       sl_host_in(&s->host,s->epoch,now_ms(),t->data_buffer,(size_t)t->actual_num_bytes)!=SL_OK)
        close_path(s);
}
static void bulk_out_done(usb_transfer_t *t) {
    bridge *s=t->context; s->out_busy=false;
    if(s->closing) return;
    if(sl_host_out_done(&s->host,s->epoch,s->out_token,now_ms(),
        t->status==USB_TRANSFER_STATUS_COMPLETED && t->actual_num_bytes>=0,
        t->actual_num_bytes>=0?(size_t)t->actual_num_bytes:0)!=SL_OK) close_path(s);
}
static void client_event(const usb_host_client_event_msg_t *event,void *arg) {
    bridge *s=arg;
    if(event->event==USB_HOST_CLIENT_EVENT_DEV_GONE && event->dev_gone.dev_hdl==s->device) {
        close_path(s); return;
    }
    if(event->event==USB_HOST_CLIENT_EVENT_NEW_DEV && !s->stopped && !s->device && !s->pending_address)
        s->pending_address=event->new_dev.address;
}
static void open_path(bridge *s,uint8_t address) {
    if(usb_host_device_open(s->client,address,&s->device)!=ESP_OK) return;
    s->closing=s->reported=s->drain_started=false;
    const usb_device_desc_t *dd=NULL; const usb_config_desc_t *cd=NULL;
    usb_device_info_t info;
    if(usb_host_device_info(s->device,&info)!=ESP_OK || info.speed!=USB_SPEED_FULL ||
       usb_host_get_device_descriptor(s->device,&dd)!=ESP_OK ||
       usb_host_get_active_config_descriptor(s->device,&cd)!=ESP_OK ||
       sl_host_attach(&s->host,(const uint8_t *)dd,dd->bLength,
           (const uint8_t *)cd,cd->wTotalLength,now_ms(),5000)!=SL_OK) {
        close_path(s); return;
    }
    s->epoch=s->host.epoch;
    if(usb_host_interface_claim(s->client,s->device,s->host.usb.interface_number,0)!=ESP_OK) {
        close_path(s); return;
    }
    s->claimed=true;
    if(usb_host_transfer_alloc(10,0,&s->control)!=ESP_OK ||
       usb_host_transfer_alloc(s->host.usb.in_mps,0,&s->in)!=ESP_OK ||
       usb_host_transfer_alloc(SL_HOST_OUT_MAX,0,&s->out)!=ESP_OK) { close_path(s); return; }
    s->control->device_handle=s->in->device_handle=s->out->device_handle=s->device;
    s->control->bEndpointAddress=0;
    s->in->bEndpointAddress=s->host.usb.bulk_in; s->out->bEndpointAddress=s->host.usb.bulk_out;
    s->control->callback=control_done; s->in->callback=bulk_in_done; s->out->callback=bulk_out_done;
    s->control->context=s->in->context=s->out->context=s;
}
static void drain(bridge *s) {
    if(!s->drain_started && s->claimed) {
        s->drain_started=true;
        /* Best effort to cancel bulk I/O. Never free memory with a callback pending.
           The disconnected-device path may already have canceled transfers. */
        (void)usb_host_endpoint_halt(s->device,s->host.usb.bulk_in);
        (void)usb_host_endpoint_flush(s->device,s->host.usb.bulk_in);
        (void)usb_host_endpoint_halt(s->device,s->host.usb.bulk_out);
        (void)usb_host_endpoint_flush(s->device,s->host.usb.bulk_out);
    }
    if(s->control_busy || s->in_busy || s->out_busy) return;
    if(s->claimed) {
        if(usb_host_interface_release(s->client,s->device,s->host.usb.interface_number)!=ESP_OK) return;
        s->claimed=false;
    }
    /* Each pointer is cleared only after its own successful free. */
    if(s->control && usb_host_transfer_free(s->control)==ESP_OK) s->control=NULL;
    if(s->in && usb_host_transfer_free(s->in)==ESP_OK) s->in=NULL;
    if(s->out && usb_host_transfer_free(s->out)==ESP_OK) s->out=NULL;
    if(s->control || s->in || s->out) return;
    if(usb_host_device_close(s->client,s->device)==ESP_OK) s->device=NULL;
}
static void process(bridge *s) {
    if(!s->device && s->pending_address) {
        uint8_t address=s->pending_address; s->pending_address=0; open_path(s,address);
    }
    if(!s->device) return;
    if(s->closing) { drain(s); return; }
    uint64_t now=now_ms();
    if(sl_host_tick(&s->host,s->epoch,now)!=SL_OK) { close_path(s); return; }
    if(s->host.state==SL_HOST_RESET) {
        if(s->control_busy) return;
        sl_hs_op op;
        sl_result r=sl_host_control_next(&s->host,s->epoch,now,&op);
        if(r==SL_WAIT) return;
        if(r!=SL_OK) { close_path(s); return; }
        if(op.local_purge) {
            /* No bulk I/O has been submitted for this opened device yet. */
            if(s->in_busy || s->out_busy ||
                sl_host_control_done(&s->host,s->epoch,op.token,now,true,NULL,0)!=SL_OK)
                close_path(s);
            return;
        }
        uint8_t *p=s->control->data_buffer;
        p[0]=op.request_type; p[1]=op.request;
        le16(p+2,op.value); le16(p+4,op.index); le16(p+6,op.length);
        s->control->num_bytes=8+op.length; s->ctrl_token=op.token; s->control_busy=true;
        if(usb_host_transfer_submit_control(s->client,s->control)!=ESP_OK) {
            s->control_busy=false; close_path(s);
        }
        return;
    }
    if(!s->in_busy) {
        /* At most one full-speed packet: preserves every FTDI status prefix. */
        s->in->num_bytes=s->host.usb.in_mps; s->in_busy=true;
        if(usb_host_transfer_submit(s->in)!=ESP_OK) { s->in_busy=false; close_path(s); return; }
    }
    if(!s->out_busy) {
        const uint8_t *data; size_t len;
        sl_result r=sl_host_next_out(&s->host,s->epoch,now,5000,&s->out_token,&data,&len);
        if(r==SL_OK) {
            memcpy(s->out->data_buffer,data,len); s->out->num_bytes=(int)len; s->out_busy=true;
            if(usb_host_transfer_submit(s->out)!=ESP_OK) { s->out_busy=false; close_path(s); }
        } else if(r!=SL_WAIT) close_path(s);
    }
    if(s->host.state==SL_HOST_READ_ONLY && !s->reported && !s->out_busy) {
        sl_usb_gate_state gate=sl_usb_gate_poll(&s->gate,now,true);
        if(gate==SL_USB_GATE_TIMEOUT) {
            ESP_LOGW(TAG,"USB probe deadline expired; reboot for fresh setup");
            close_path(s); return;
        }
        const uint8_t *v=s->host.version; s->reported=true;
        ESP_LOGI(TAG,"SCv2 firmware %u.%u revision %" PRIu32 "; read-only probe complete",
            (unsigned)((v[0]<<8)|v[1]),(unsigned)((v[2]<<8)|v[3]),
            ((uint32_t)v[4]<<24)|((uint32_t)v[5]<<16)|((uint32_t)v[6]<<8)|v[7]);
        if(gate==SL_USB_GATE_PROBE_DONE) {
            ESP_LOGI(TAG,"Probe complete; closing logical host path");
            close_path(s); return;
        }
    }
#if CONFIG_SUMMERLINK_ENABLE_LAN
    if(s->host.state==SL_HOST_READ_ONLY && s->reported && !s->out_busy) {
        sl_wifi_status status=sl_wifi_status_at(now);
        if(status==SL_WIFI_FAILED) close_path(s);
        else if(!s->host.game_prepared &&
            !sl_wifi_prepare(&s->host))
            close_path(s);
        else if(status==SL_WIFI_READY && sl_host_game_ready(&s->host) &&
                !sl_wifi_session_started() && !sl_wifi_arm(&s->host,now))
            close_path(s);
    }
    if(sl_wifi_session_started() && !sl_wifi_pump(&s->host,now)) close_path(s);
#endif
}
static void host_library_task(void *arg) {
    (void)arg;
    for(;;) {
        uint32_t events;
        if(usb_host_lib_handle_events(portMAX_DELAY,&events)!=ESP_OK) vTaskDelay(pdMS_TO_TICKS(10));
    }
}
void app_main(void) {
#if !CONFIG_SUMMERLINK_ENABLE_USB_PROBE
    ESP_LOGW(TAG,"USB probe disabled. Review board power/USB design before enabling it.");
    /* Keep the USB adapter compiled even in the disabled default. */
    return;
#endif
    sl_runtime_config runtime;
    const bool enable_lan=
#if CONFIG_SUMMERLINK_ENABLE_LAN
        true;
#else
        false;
#endif
    if(!sl_local_setup(enable_lan,&runtime))return;
#if CONFIG_SUMMERLINK_ENABLE_LAN
    bool wifi_ok=sl_wifi_init(&runtime);
    sl_secure_clear(&runtime,sizeof runtime);
    if(!wifi_ok) { sl_wifi_end();sl_wifi_quiesce();sl_local_stop();ESP_LOGE(TAG,"LAN initialization failed; reboot for new setup"); return; }
#else
    sl_secure_clear(&runtime,sizeof runtime);
#endif
    sl_host_init(&b.host);
    const usb_host_config_t cfg={.skip_phy_setup=false,.root_port_unpowered=true,.intr_flags=ESP_INTR_FLAG_LEVEL1};
    if(usb_host_install(&cfg)!=ESP_OK) {
        sl_wifi_end();sl_wifi_quiesce();sl_local_stop();ESP_LOGE(TAG,"USB host install failed");return;
    }
    if(xTaskCreate(host_library_task,"sl_usb_lib",4096,NULL,5,NULL)!=pdPASS) {
        (void)usb_host_lib_set_root_port_power(false);
        sl_wifi_end();sl_wifi_quiesce();sl_local_stop();ESP_LOGE(TAG,"USB host task creation failed");return;
    }
    const usb_host_client_config_t client_cfg={.is_synchronous=false,.max_num_event_msg=5,
        .async={.client_event_callback=client_event,.callback_arg=&b}};
    if(usb_host_client_register(&client_cfg,&b.client)!=ESP_OK) {
        (void)usb_host_lib_set_root_port_power(false);
        sl_wifi_end();sl_wifi_quiesce();sl_local_stop();ESP_LOGE(TAG,"USB client registration failed");return;
    }
    if(usb_host_lib_set_root_port_power(true)!=ESP_OK) {
        (void)usb_host_lib_set_root_port_power(false);
        sl_wifi_end();sl_wifi_quiesce();sl_local_stop();ESP_LOGE(TAG,"USB root-port enable failed");return;
    }
    sl_usb_gate_start(&b.gate,now_ms(),enable_lan);
    for(;;) {
        /* Library callbacks and state-machine actions are serialized on this task. */
        if(!b.stopped && sl_local_abort_requested()) {
            b.stopped=true;b.pending_address=0;
            close_path(&b);sl_wifi_quiesce();sl_local_stop();
            ESP_LOGW(TAG,"Local abort: session stopped. Reboot for fresh setup.");
        }
#if CONFIG_SUMMERLINK_ENABLE_LAN
        if(!b.stopped && sl_wifi_status_at(now_ms())==SL_WIFI_FAILED)close_path(&b);
#endif
        if(!b.stopped && sl_usb_gate_poll(&b.gate,now_ms(),false)==SL_USB_GATE_TIMEOUT) {
            ESP_LOGW(TAG,"USB probe deadline expired; reboot for fresh setup");
            close_path(&b);
        }
        if(b.stopped && !b.root_disabled) {
            /* Logical root-port disable; external VBUS hardware is board-specific. */
            b.root_disabled=true;
            if(usb_host_lib_set_root_port_power(false)!=ESP_OK)
                ESP_LOGW(TAG,"USB root-port disable not acknowledged");
        }
        TickType_t poll=pdMS_TO_TICKS(1);
        esp_err_t err=usb_host_client_handle_events(b.client,poll?poll:1);
        if(err!=ESP_OK && err!=ESP_ERR_TIMEOUT) {
            ESP_LOGE(TAG,"USB client error: %s",esp_err_to_name(err)); close_path(&b);
        }
        process(&b);
        sl_wifi_quiesce();
        if(b.stopped)sl_local_stop();
    }
}
