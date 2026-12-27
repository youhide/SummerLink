#ifndef SL_USB_GATE_H
#define SL_USB_GATE_H
#include <stdbool.h>
#include <stdint.h>

/* One authorized USB attempt per boot. This gate controls logical host
 * lifetime, not the physical board VBUS switch. */
#define SL_USB_PROBE_DEADLINE_MS UINT64_C(20000)
typedef enum {
    SL_USB_GATE_WAITING = 0,
    SL_USB_GATE_READY,
    SL_USB_GATE_PROBE_DONE,
    SL_USB_GATE_TIMEOUT
} sl_usb_gate_state;
typedef struct {
    sl_usb_gate_state state;
    uint64_t started;
    bool lan;
} sl_usb_gate;
void sl_usb_gate_start(sl_usb_gate *gate, uint64_t now, bool lan);
sl_usb_gate_state sl_usb_gate_poll(sl_usb_gate *gate, uint64_t now, bool probe_verified);
#endif
