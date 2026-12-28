#include "stadium_action.h"
static sl_result fail(sl_action_gate *g){g->failed=true;return SL_BAD;}
sl_result sl_action_gate_init(sl_action_gate *g,uint64_t session){
    memset(g,0,sizeof *g);
    if(!session)return fail(g);
    g->session=session;g->next=1;return SL_OK;
}
sl_result sl_action_gate_begin(sl_action_gate *g,uint64_t digest,unsigned mask){
    if(g->failed||g->active||!digest||!mask||mask>3||g->next==UINT32_MAX)return fail(g);
    g->digest=digest;g->mask=(uint8_t)mask;g->seen=0;g->active=true;return SL_OK;
}
sl_result sl_action_gate_submit(sl_action_gate *g,const sl_action *a){
    if(g->failed||!sl_action_valid(a)||a->session!=g->session)return fail(g);
    if(a->decision<g->next)return SL_STALE;
    if(!g->active||a->decision!=g->next||a->digest!=g->digest||a->mask!=g->mask)return fail(g);
    unsigned bit=1u<<a->role;
    if(g->seen&bit)return sl_action_same(&g->pair[a->role],a)?SL_OK:fail(g);
    g->pair[a->role]=*a;g->seen|=(uint8_t)bit;return SL_OK;
}
sl_result sl_action_gate_take(sl_action_gate *g,sl_action out[2]){
    if(g->failed||!g->active)return SL_BAD;
    if(g->seen!=3)return SL_WAIT;
    out[0]=g->pair[0];out[1]=g->pair[1];g->next++;g->active=false;return SL_OK;
}
