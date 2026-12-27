#include "usb_gate.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
    sl_usb_gate g;
    for(unsigned role=0;role<2;role++) {
        sl_usb_gate_start(&g,100,role!=0);
        assert(sl_usb_gate_poll(&g,100,false)==SL_USB_GATE_WAITING);
        assert(sl_usb_gate_poll(&g,20099,false)==SL_USB_GATE_WAITING);
        assert(sl_usb_gate_poll(&g,20100,true)==SL_USB_GATE_TIMEOUT);
        assert(sl_usb_gate_poll(&g,20101,true)==SL_USB_GATE_TIMEOUT);
        sl_usb_gate_start(&g,100,role!=0);
        assert(sl_usb_gate_poll(&g,99,true)==SL_USB_GATE_TIMEOUT);
        sl_usb_gate_start(&g,100,role!=0);
        sl_usb_gate_state expected=role ? SL_USB_GATE_READY : SL_USB_GATE_PROBE_DONE;
        assert(sl_usb_gate_poll(&g,20099,true)==expected);
        assert(sl_usb_gate_poll(&g,40000,false)==expected);
    }
    sl_usb_gate_start(&g,UINT64_MAX-10,false);
    assert(sl_usb_gate_poll(&g,UINT64_MAX,true)==SL_USB_GATE_PROBE_DONE);
    puts("USB probe gate: timeout, exact boundary, late success, regression, terminal probe and LAN continuation: PASS");
}
