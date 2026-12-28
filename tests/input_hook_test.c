#include "input_hook.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    sl_game g[2];
    sl_pacer p[2];
    sl_input_hook h[2];
    for(unsigned role=0;role<2;role++) {
        assert(sl_game_init(&g[role],1,role)==SL_OK);
        assert(sl_pacer_init(&p[role],16667,0,0)==SL_OK);
        sl_input_hook_init(&h[role]);
        sl_input local={role+1,role?20:-20,0},peer={2-role,role?-20:20,0};
        assert(sl_game_capture(&g[role],local)==SL_OK);
        assert(sl_input_hook_begin(&h[role],&p[role],&g[role],0)==SL_WAIT);
        sl_input v;
        assert(sl_input_hook_read(&h[role],0,&v)==SL_WAIT);
        assert(g[role].lockstep.next==0);
        assert(sl_put(&g[role].lockstep,1-role,0,peer)==SL_OK);
        assert(sl_input_hook_begin(&h[role],&p[role],&g[role],0)==SL_OK);
        assert(h[role].frame==0 && g[role].lockstep.next==1);
        for(unsigned i=0;i<100;i++) {
            assert(sl_input_hook_read(&h[role],0,&v)==SL_OK && v.buttons==1 && v.x==-20);
            assert(sl_input_hook_read(&h[role],1,&v)==SL_OK && v.buttons==2 && v.x==20);
        }
        assert(g[role].lockstep.next==1);
        assert(sl_input_hook_end(&h[role])==SL_OK);
        assert(sl_input_hook_read(&h[role],0,&v)==SL_WAIT);
        assert(sl_input_hook_begin(&h[role],&p[role],&g[role],1)==SL_WAIT);
        assert(sl_input_hook_end(&h[role])==SL_BAD);
        assert(sl_input_hook_begin(&h[role],&p[role],&g[role],16667)==SL_BAD);
    }
    puts("controller hook: both roles, stall, repeated polls and illegal lifecycle passed");
}
