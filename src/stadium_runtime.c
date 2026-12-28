#include "stadium_runtime.h"
#include <string.h>
enum { POLL_LIMIT_US=5000000, SEND_INTERVAL_US=8000 };
static sl_result fail(sl_stadium_runtime *s) {
    s->failed=true;
    s->waiting=false;
    s->game.failed=true;
    return SL_BAD;
}
void sl_stadium_runtime_init(sl_stadium_runtime *s) {
    memset(s,0,sizeof *s);
}
void sl_stadium_runtime_abort(sl_stadium_runtime *s) {
    (void)fail(s);
}
sl_result sl_stadium_runtime_start(sl_stadium_runtime *s,uint64_t session,unsigned role,
                                  sl_cart_read32 rd,sl_cart_write32 wr,void *ctx,uint64_t now) {
    if(s->started||s->failed||!rd||!wr||sl_game_init(&s->game,session,role)!=SL_OK)
        return fail(s);
    sl_cart_init(&s->cart,rd,wr,ctx,now);
    if(s->cart.state==SL_CART_FAILED)return fail(s);
    s->started=true;
    s->last_time=now;
    s->next_send=now;
    return SL_OK;
}
sl_result sl_stadium_runtime_poll(sl_stadium_runtime *s,sl_input sample,uint64_t now) {
    if(!s->started||s->failed||s->waiting||now<s->last_time||UINT64_MAX-now<POLL_LIMIT_US)
        return fail(s);
    s->last_time=now;
    s->deadline=now+POLL_LIMIT_US;
    s->sample=sample;
    s->waiting=true;
    s->captured=false;
    return SL_OK;
}
sl_result sl_stadium_runtime_step(sl_stadium_runtime *s,uint64_t now,sl_input confirmed[2]) {
    if(!s->started||s->failed||!confirmed||now<s->last_time)return fail(s);
    if(s->waiting&&now>=s->deadline)return fail(s);
    s->last_time=now;
    /* The device state machine performs at most one PI word operation here. */
    if(sl_cart_step(&s->cart,now)==SL_BAD)return fail(s);
    uint8_t packet[SL_CART_PAYLOAD],ack[SL_APP_HEADER];
    size_t n;
    sl_result r=sl_cart_take(&s->cart,packet,&n);
    if(r==SL_OK){
        if(sl_game_remote(&s->game,packet,n,ack)!=SL_OK||
           sl_cart_queue_ack(&s->cart,ack,sizeof ack)!=SL_OK)return fail(s);
    }else if(r==SL_BAD)return fail(s);
    if(s->waiting&&!s->captured){
        r=sl_game_capture(&s->game,s->sample);
        if(r==SL_BAD)return fail(s);
        if(r==SL_OK){s->captured=true;s->next_send=now;}
    }
    if(now>=s->next_send){
        if(UINT64_MAX-now<SEND_INTERVAL_US)return fail(s);
        s->next_send=now+SEND_INTERVAL_US;
        n=sl_game_inputs(&s->game,packet);
        if(n&&sl_cart_queue_input(&s->cart,packet,n)!=SL_OK)return fail(s);
    }
    if(!s->waiting||!s->captured)return SL_WAIT;
    r=sl_game_tick(&s->game,confirmed);
    if(r==SL_BAD)return fail(s);
    if(r==SL_OK){
        s->waiting=false;
        /* Queue cumulative progress even if no subsequent poll is captured. */
        n=sl_game_inputs(&s->game,packet);
        if(!n||sl_cart_queue_input(&s->cart,packet,n)!=SL_OK)return fail(s);
    }
    return r;
}
