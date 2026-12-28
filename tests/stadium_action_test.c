#include "stadium_action.h"
#include <assert.h>
#include <stdio.h>
int main(void){
    sl_action_gate a,b;assert(sl_action_gate_init(&a,42)==SL_OK&&sl_action_gate_init(&b,42)==SL_OK);
    for(unsigned n=1;n<=4096;n++){
        uint64_t digest=0x70000000+n;
        unsigned mask=n%3+1;
        assert(sl_action_gate_begin(&a,digest,mask)==SL_OK&&sl_action_gate_begin(&b,digest,mask)==SL_OK);
        sl_action x[2];
        for(unsigned role=0;role<2;role++){
            x[role]=(sl_action){42,digest,n,(uint8_t)role,(uint8_t)mask,
                (uint8_t)((mask&(1u<<role))?SL_ACTION_SWITCH:SL_ACTION_PASS),
                (uint8_t)((mask&(1u<<role))?(n+role)%6:0)};
            uint8_t wire[SL_ACTION_SIZE];sl_action y;
            assert(sl_action_encode(wire,&x[role])==sizeof wire&&sl_action_decode(wire,sizeof wire,&y)&&sl_action_same(&x[role],&y));
            wire[7]=255;assert(!sl_action_decode(wire,sizeof wire,&y));
        }
        sl_action out[2],peer[2];
        assert(sl_action_gate_submit(&a,&x[0])==SL_OK&&sl_action_gate_take(&a,out)==SL_WAIT);
        assert(sl_action_gate_submit(&b,&x[1])==SL_OK&&sl_action_gate_take(&b,peer)==SL_WAIT);
        assert(sl_action_gate_submit(&a,&x[0])==SL_OK&&sl_action_gate_submit(&b,&x[1])==SL_OK);
        assert(sl_action_gate_submit(&a,&x[1])==SL_OK&&sl_action_gate_submit(&b,&x[0])==SL_OK);
        assert(sl_action_gate_take(&a,out)==SL_OK&&sl_action_gate_take(&b,peer)==SL_OK);
        assert(sl_action_same(&out[0],&peer[0])&&sl_action_same(&out[1],&peer[1]));
        assert(sl_action_gate_submit(&a,&x[0])==SL_STALE);
    }
    sl_action x={42,123,1,0,3,SL_ACTION_MOVE,2};
    for(unsigned fault=0;fault<6;fault++){
        assert(sl_action_gate_init(&a,42)==SL_OK&&sl_action_gate_begin(&a,123,3)==SL_OK);
        sl_action bad=x;
        switch(fault){
            case 0: bad.digest++;break;
            case 1: bad.decision++;break;
            case 2: bad.session++;break;
            case 3: bad.slot=4;break;
            case 4: bad.mask=1;break;
            case 5: assert(sl_action_gate_submit(&a,&x)==SL_OK);bad.slot=1;break;
        }
        assert(sl_action_gate_submit(&a,&bad)==SL_BAD&&a.failed);
    }
    puts("4096 semantic decisions, reordered/duplicate roles, forced replacement mask, stale and conflicting identity/slot rejection passed");
}
