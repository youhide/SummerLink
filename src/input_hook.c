#include "input_hook.h"
#include <string.h>

void sl_input_hook_init(sl_input_hook *h) {memset(h,0,sizeof *h);}
sl_result sl_input_hook_begin(sl_input_hook *h,sl_pacer *p,sl_game *g,uint64_t now) {
    if(h->failed || h->active) {h->failed=true;return SL_BAD;}
    uint32_t frame=g->lockstep.next;
    sl_result r=sl_pacer_tick(p,g,now,h->input);
    if(r==SL_OK) {h->active=true;h->frame=frame;}
    else if(r!=SL_WAIT) h->failed=true;
    return r;
}
sl_result sl_input_hook_read(const sl_input_hook *h,unsigned player,sl_input *out) {
    if(h->failed || player>1 || !out)return SL_BAD;
    if(!h->active)return SL_WAIT;
    *out=h->input[player];return SL_OK;
}
sl_result sl_input_hook_end(sl_input_hook *h) {
    if(h->failed || !h->active) {h->failed=true;return SL_BAD;}
    h->active=false;return SL_OK;
}
