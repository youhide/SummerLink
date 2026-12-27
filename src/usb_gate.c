#include "usb_gate.h"

void sl_usb_gate_start(sl_usb_gate *gate, uint64_t now, bool lan) {
    *gate = (sl_usb_gate){.state=SL_USB_GATE_WAITING,.started=now,.lan=lan};
}

sl_usb_gate_state sl_usb_gate_poll(sl_usb_gate *gate, uint64_t now, bool probe_verified) {
    if(gate->state!=SL_USB_GATE_WAITING)return gate->state;
    if(now<gate->started || now-gate->started>=SL_USB_PROBE_DEADLINE_MS)
        gate->state=SL_USB_GATE_TIMEOUT;
    else if(probe_verified)
        gate->state=gate->lan ? SL_USB_GATE_READY : SL_USB_GATE_PROBE_DONE;
    return gate->state;
}
