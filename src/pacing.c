#include "pacing.h"
#include <string.h>
static bool clock_ok(sl_pacer *p,uint64_t now) {
    if(p->failed || now<p->last || UINT64_MAX-now<p->period_us) {p->failed=true;return false;}
    p->last=now;return true;
}
sl_result sl_pacer_init(sl_pacer *p,uint32_t period,unsigned lookahead,uint64_t now) {
    if(!period || lookahead>=SL_WINDOW || UINT64_MAX-now<period) return SL_BAD;
    memset(p,0,sizeof *p);p->period_us=period;p->lookahead=lookahead;
    p->last=p->next_sample=p->next_tick=now;return SL_OK;
}
bool sl_pacer_sample_due(sl_pacer *p,uint64_t now) {
    if(!clock_ok(p,now) || now<p->next_sample) return false;
    p->next_sample=now+p->period_us;return true;
}
sl_result sl_pacer_tick(sl_pacer *p,sl_game *g,uint64_t now,sl_input out[2]) {
    if(!clock_ok(p,now)) return SL_BAD;
    if(now<p->next_tick) return SL_WAIT;
    sl_result r=sl_game_tick_delayed(g,p->lookahead,out);
    if(r==SL_OK) p->next_tick=now+p->period_us;
    return r;
}
