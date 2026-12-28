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
sl_result sl_stadium_runtime_enter_actions(sl_stadium_runtime *s){
    if(!s->started||s->failed||s->waiting)return fail(s);
    s->semantic_mode=true;
    s->cart.input_len=0;
    return SL_OK;
}
sl_result sl_stadium_runtime_poll(sl_stadium_runtime *s,sl_input sample,uint64_t now) {
    if(!s->started||s->failed||s->semantic_mode||s->waiting||now<s->last_time||UINT64_MAX-now<POLL_LIMIT_US)
        return fail(s);
    s->last_time=now;
    s->deadline=now+POLL_LIMIT_US;
    s->sample=sample;
    s->waiting=true;
    s->captured=false;
    return SL_OK;
}
static bool receive_action(void *ctx,const uint8_t *packet,size_t n){
    sl_stadium_runtime *s=ctx;sl_action a;
    if(!sl_action_decode(packet,n,&a)||a.session!=s->game.lockstep.session||a.role!=1-s->game.player)return false;
    if(s->action_pending)return sl_action_same(&s->remote_action,&a);
    s->remote_action=a;s->action_pending=true;return true;
}
static bool receive_terminal(void *ctx,const uint8_t *packet,size_t n){
    sl_stadium_runtime *s=ctx;sl_terminal a;
    if(!s->semantic_mode||!sl_terminal_decode(packet,n,&a)||a.type!=SL_TERMINAL_CONFIRM||
       a.session!=s->game.lockstep.session||a.role!=1-s->game.player)return false;
    if(s->terminal_pending)return s->remote_terminal.digest==a.digest&&s->remote_terminal.frame==a.frame&&s->remote_terminal.winner==a.winner;
    s->remote_terminal=a;s->terminal_pending=true;return true;
}
sl_result sl_stadium_runtime_take_terminal(sl_stadium_runtime *s,sl_terminal *out){
    if(s->failed||!out)return SL_BAD;
    if(!s->terminal_pending)return SL_WAIT;
    *out=s->remote_terminal;s->terminal_pending=false;return SL_OK;
}
sl_result sl_stadium_runtime_take_action(sl_stadium_runtime *s,sl_action *out){
    if(s->failed||!out)return SL_BAD;
    if(!s->action_pending)return SL_WAIT;
    *out=s->remote_action;s->action_pending=false;return SL_OK;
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
        if(n>=SL_APP_HEADER+4&&!memcmp(packet+SL_APP_HEADER,SL_ACTION_MAGIC,4))
            r=sl_app_receive(&s->game.control,packet,n,receive_action,s,ack);
        else if(n>=SL_APP_HEADER+4&&!memcmp(packet+SL_APP_HEADER,SL_TERMINAL_MAGIC,4))
            r=sl_app_receive(&s->game.control,packet,n,receive_terminal,s,ack);
        else r=sl_game_remote(&s->game,packet,n,ack);
        if(r!=SL_OK||sl_cart_queue_ack(&s->cart,ack,sizeof ack)!=SL_OK)return fail(s);
    }else if(r==SL_BAD)return fail(s);
    if(s->waiting&&!s->captured){
        r=sl_game_capture(&s->game,s->sample);
        if(r==SL_BAD)return fail(s);
        if(r==SL_OK){s->captured=true;s->next_send=now;}
    }
    if(!s->semantic_mode&&now>=s->next_send){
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
