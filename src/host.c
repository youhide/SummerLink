#include "host.h"
#include <string.h>

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0]|((uint16_t)p[1]<<8)); }
static bool full_speed_bulk(uint16_t n) { return n==8 || n==16 || n==32 || n==64; }
sl_result sl_usb_describe(const uint8_t *d,size_t dn,const uint8_t *c,size_t cn,sl_usb_device *out) {
    if (dn!=18 || d[0]!=18 || d[1]!=1 || le16(d+8)!=0x0403 || le16(d+10)!=0x6014 ||
        !full_speed_bulk(d[7]) || !d[17] || cn<9 || c[0]!=9 || c[1]!=2 ||
        le16(c+2)!=cn || c[4]!=1 || !c[5]) return SL_BAD;
    sl_usb_device candidate={.configuration=c[5]};
    /* FT232H is a single-interface bridge. Reject unproven alternatives rather
       than selecting a possibly unrelated interface or alternate setting. */
    bool seen=false; unsigned endpoints=0;
    for(size_t pos=9;pos<cn;) {
        const uint8_t *p=c+pos; size_t len=p[0];
        if (cn-pos<2 || len<2 || len>cn-pos) return SL_BAD;
        if (p[1]==4) {
            if (len!=9 || seen || p[2]!=0 || p[3]!=0 || p[4]!=2 || p[5]!=0xff) return SL_BAD;
            seen=true; candidate.interface_number=p[2]; candidate.control_index=(uint16_t)p[2]+1;
        } else if (p[1]==5) {
            if (len<7 || !seen || endpoints==2 || (p[2]&0x70) || !(p[2]&0x0f) ||
                p[3]!=2 || !full_speed_bulk(le16(p+4))) return SL_BAD;
            if (p[2]&0x80) {
                if (candidate.bulk_in) return SL_BAD;
                candidate.bulk_in=p[2]; candidate.in_mps=le16(p+4);
            } else {
                if (candidate.bulk_out) return SL_BAD;
                candidate.bulk_out=p[2]; candidate.out_mps=le16(p+4);
            }
            ++endpoints;
        } else if (p[1]==1 || p[1]==2) return SL_BAD;
        pos+=len;
    }
    if (!seen || endpoints!=2 || !candidate.bulk_in || !candidate.bulk_out) return SL_BAD;
    *out=candidate; return SL_OK;
}

static sl_result fault(sl_host *h) {
    sl_timeout(&h->stream); sl_hs_disconnect(&h->handshake); sl_app_disconnect(&h->app);
#ifdef SL_PARTY_HOST
    h->party_prepared=h->party_enabled=h->party_tx_pending=false;
    h->party_count=h->party_head=h->party_tx_kind=0;
#endif
    h->out_pending=h->awaiting_response=false; h->input_pending=false; h->semantic_count=h->semantic_head=0; h->semantic_enabled=h->semantic_started=false; h->game_enabled=h->game_prepared=h->game_ready=false; h->state=SL_HOST_FAULT; return SL_BAD;
}
static sl_result active_epoch(sl_host *h,uint64_t epoch) {
    return h->epoch==epoch && h->state!=SL_HOST_OFFLINE && h->state!=SL_HOST_FAULT ? SL_OK:SL_STALE;
}
sl_result sl_host_tick(sl_host *h,uint64_t epoch,uint64_t now) {
    if (active_epoch(h,epoch)!=SL_OK) return SL_STALE;
    if (now<h->last_time) return fault(h);
    h->last_time=now;
    if (h->state==SL_HOST_RESET && now>=h->handshake.deadline) return fault(h);
    if ((h->out_pending || h->awaiting_response) && now>=h->deadline) return fault(h);
    return SL_OK;
}
void sl_host_init(sl_host *h) {
    memset(h,0,sizeof *h); sl_hs_init(&h->handshake); sl_timeout(&h->stream);
}
sl_result sl_host_attach(sl_host *h,const uint8_t *d,size_t dn,const uint8_t *c,size_t cn,uint64_t now,uint32_t timeout) {
    if (h->state!=SL_HOST_OFFLINE && h->state!=SL_HOST_FAULT) return SL_BAD;
    if (h->epoch==UINT64_MAX || sl_usb_describe(d,dn,c,cn,&h->usb)!=SL_OK) return SL_BAD;
    if (sl_hs_start(&h->handshake,h->usb.control_index,now,timeout)!=SL_OK) return SL_BAD;
    ++h->epoch; h->last_time=now; h->state=SL_HOST_RESET;
    h->out_pending=h->awaiting_response=false;
    memset(h->version,0,sizeof h->version);
    sl_timeout(&h->stream); return SL_OK;
}
sl_result sl_host_control_next(sl_host *h,uint64_t epoch,uint64_t now,sl_hs_op *op) {
    sl_result r=sl_host_tick(h,epoch,now);
    if(r!=SL_OK) return r;
    if(h->state!=SL_HOST_RESET) return SL_WAIT;
    r=sl_hs_next(&h->handshake,now,op);
    return r==SL_BAD?fault(h):r;
}
sl_result sl_host_control_done(sl_host *h,uint64_t epoch,uint64_t token,uint64_t now,bool ok,const uint8_t *p,size_t n) {
    if(active_epoch(h,epoch)!=SL_OK || h->state!=SL_HOST_RESET ||
       !h->handshake.outstanding || token!=h->handshake.token) return SL_STALE;
    sl_result r=sl_host_tick(h,epoch,now); if(r!=SL_OK) return r;
    r=sl_hs_complete(&h->handshake,token,now,ok,p,n);
    if(r==SL_BAD) return fault(h);
    if(h->handshake.state==SL_HS_READY) {
        if(sl_hs_enable_stream(&h->handshake,&h->stream)!=SL_OK) return fault(h);
        h->state=SL_HOST_ID;
    }
    return r;
}
static void be32(uint8_t *p,uint32_t x) {
    p[0]=(uint8_t)(x>>24); p[1]=(uint8_t)(x>>16); p[2]=(uint8_t)(x>>8); p[3]=(uint8_t)x;
}
sl_result sl_host_next_out(sl_host *h,uint64_t epoch,uint64_t now,uint32_t timeout,uint64_t *token,const uint8_t **data,size_t *len) {
    sl_result r=sl_host_tick(h,epoch,now); if(r!=SL_OK) return r;
    if(h->out_pending || h->awaiting_response || h->state==SL_HOST_RESET || h->state==SL_HOST_READ_ONLY) return SL_WAIT;
    if(!timeout || UINT64_MAX-now<timeout || h->out_token==UINT64_MAX) return fault(h);
    if(h->state==SL_HOST_ID || h->state==SL_HOST_VERSION) {
        r=sl_query(&h->stream,h->state==SL_HOST_ID?'v':'V',h->out);
        if(r!=SL_OK) return fault(h);
        h->out_len=12;
    } else if(h->state==SL_HOST_APP) {
#ifdef SL_PARTY_HOST
        if(h->party_enabled){
            if(!h->party_tx_pending)return SL_WAIT;
            unsigned kind;uint32_t tick;const uint8_t *payload;
            if(!sl_party_cart_decode(h->party_tx,SL_PARTY_CART_WIRE,h->app.session,h->party_port,h->party_mask,&kind,&tick,&payload))return fault(h);
            h->party_tx_kind=(uint8_t)kind;h->party_tx_tick=tick;
            memcpy(h->out,"CMDU",4);be32(h->out+4,h->datatype);be32(h->out+8,SL_PARTY_CART_WIRE);
            memcpy(h->out+12,h->party_tx,SL_PARTY_CART_WIRE);h->out_len=12+SL_PARTY_CART_WIRE;
            h->party_tx_pending=false;
        }else
#endif
        {
        if(h->app.status==SL_APP_IDLE) return SL_WAIT;
        const uint8_t *p; size_t n;
        /* Only first dispatch: SC64 USB_WRITE has no correlated completion,
           so a missing ACK or DATA_FLUSHED never triggers a blind retry. */
        if(h->app.tries) return fault(h);
        r=sl_app_send_due(&h->app,now,timeout,&p,&n);
        if(r!=SL_OK) return fault(h);
        memcpy(h->out,"CMDU",4); be32(h->out+4,h->datatype); be32(h->out+8,(uint32_t)n);
        memcpy(h->out+12,p,n); h->out_len=12+n;
        }
    } else return SL_WAIT;
    h->deadline=now+timeout; h->out_pending=h->awaiting_response=true;
    *token=++h->out_token; *data=h->out; *len=h->out_len;
    return SL_OK;
}
sl_result sl_host_out_done(sl_host *h,uint64_t epoch,uint64_t token,uint64_t now,bool ok,size_t actual) {
    if(active_epoch(h,epoch)!=SL_OK || !h->out_pending || h->out_token!=token) return SL_STALE;
    sl_result r=sl_host_tick(h,epoch,now); if(r!=SL_OK) return r;
    if(!ok || actual!=h->out_len) return fault(h);
    h->out_pending=false; return SL_OK;
}
static bool frame(void *ctx,sl_kind k,uint8_t id,const uint8_t *p,size_t n) {
    sl_host *h=ctx;
    if(k==SL_ERR) return false;
    if(k==SL_CMP) {
        if(!h->awaiting_response) return false;
        if(h->state==SL_HOST_ID && id=='v') h->state=SL_HOST_VERSION;
        else if(h->state==SL_HOST_VERSION && id=='V') {
            memcpy(h->version,p,8); h->state=SL_HOST_READ_ONLY;
        } else return false;
        h->awaiting_response=false; return true;
    }
    if(id=='G') return false; /* Uncorrelated discard: fail closed. */
    if(id!='U') return true;
#ifdef SL_PARTY_HOST
    if(h->party_prepared&&(h->state==SL_HOST_READ_ONLY||h->party_enabled)&&n>=4&&p[0]==h->datatype){
        unsigned kind;uint32_t tick;const uint8_t *payload;
        if(!sl_party_cart_decode(p+4,n-4,h->prepared_session,h->party_port,h->party_mask,&kind,&tick,&payload))
            return h->state==SL_HOST_READ_ONLY; /* never arm from malformed/legacy traffic */
        if(kind!=SL_PARTY_OFFER&&kind!=SL_PARTY_RECEIPT&&kind!=SL_PARTY_TERMINAL)return false;
        if(h->state==SL_HOST_READ_ONLY){if(kind!=SL_PARTY_OFFER||tick!=1)return true;h->game_ready=true;}
        else if(kind==SL_PARTY_RECEIPT||kind==SL_PARTY_TERMINAL) {
            /* Only the exact outstanding bundle/end receipt may release the
             * physical USB dispatch. No blind write replay on timeout. */
            unsigned expected=h->party_tx_kind==SL_PARTY_BUNDLE?SL_PARTY_RECEIPT:SL_PARTY_TERMINAL;
            if(h->awaiting_response&&kind==expected&&tick==h->party_tx_tick)h->awaiting_response=false;
        }
        for(unsigned i=0;i<h->party_count;i++){
            unsigned pos=(h->party_head+i)%2;
            if(!memcmp(h->party_packets[pos],p+4,SL_PARTY_CART_WIRE))return true;
        }
        if(h->party_count>=2)return false;
        unsigned pos=(h->party_head+h->party_count)%2;
        memcpy(h->party_packets[pos],p+4,SL_PARTY_CART_WIRE);h->party_count++;return true;
    }
#endif

    if(h->state==SL_HOST_READ_ONLY && h->game_prepared && p[0]==h->datatype && n>=8 && !memcmp(p+4,SL_INPUT_MAGIC,4)) {
        sl_input_packet packet;
        if(sl_decode_inputs(h->prepared_session,h->local_player,p+4,n-4,&packet)==SL_OK &&
            packet.first==0 && packet.progress==0) {
            h->game_ready=true;
            if(!h->input_pending) {memcpy(h->input_packet,p+4,n-4);h->input_length=n-4;h->input_pending=true;}
        }
        return true;
    }
    if(h->state!=SL_HOST_APP || p[0]!=h->datatype) return true;
    if(n<4) return false;
    if(h->game_enabled&&h->semantic_enabled&&n>=8&&
       (!memcmp(p+4,SL_PHASE_MAGIC,4)||!memcmp(p+4,SL_ACTION_MAGIC,4)||!memcmp(p+4,SL_TERMINAL_MAGIC,4))){
        sl_phase phase;sl_action action;sl_terminal terminal;
        bool start=sl_phase_decode(p+4,n-4,&phase);
        bool valid=start?(phase.session==h->app.session&&phase.role==h->local_player):
            sl_action_decode(p+4,n-4,&action)?(action.session==h->app.session&&action.role==h->local_player):
            sl_terminal_decode(p+4,n-4,&terminal)&&(terminal.type!=SL_TERMINAL_CONFIRM&&terminal.session==h->app.session&&terminal.role==h->local_player);
        if(!valid||start==h->semantic_started)return false;
        if(h->semantic_count>=2)return false; /* never overwrite a semantic choice */
        if(start)h->semantic_started=true; /* retain the final pre-phase outbound window */
        unsigned slot=(h->semantic_head+h->semantic_count)%2;
        memcpy(h->semantic_packet[slot],p+4,n-4);h->semantic_length[slot]=n-4;h->semantic_count++;
        return true;
    }
    if(h->game_enabled && n>=8 && !memcmp(p+4,SL_INPUT_MAGIC,4)) {
        if(h->semantic_started)return false;
        sl_input_packet packet;
        sl_result r=sl_decode_inputs(h->app.session,h->local_player,p+4,n-4,&packet);
        if(r==SL_STALE) return true;
        if(r!=SL_OK) return false;
        /* Bounded one-packet mailbox. Caller drains promptly; preserve the
           pending packet rather than silently overwrite it. Redundant game
           windows can retransmit any later dropped input. */
        if(!h->input_pending) {
            memcpy(h->input_packet,p+4,n-4); h->input_length=n-4; h->input_pending=true;
        }
        return true;
    }
    sl_result r=sl_app_ack(&h->app,p+4,n-4);
    if(r==SL_STALE) return true;
    if(r!=SL_OK || !h->awaiting_response) return false;
    h->awaiting_response=false; return true;
}
sl_result sl_host_in(sl_host *h,uint64_t epoch,uint64_t now,const uint8_t *p,size_t n) {
    sl_result r=sl_host_tick(h,epoch,now); if(r!=SL_OK) return r;
    if(h->state==SL_HOST_RESET) return SL_WAIT;
    r=sl_ftdi_in(&h->stream,p,n,h->usb.in_mps,frame,h);
    return r==SL_OK?SL_OK:fault(h);
}
sl_result sl_host_arm_app(sl_host *h,uint64_t session,uint8_t datatype) {
    if(h->state!=SL_HOST_READ_ONLY || h->out_pending || h->awaiting_response ||
       !session || session==h->app.session) return SL_BAD;
    sl_app_sender_init(&h->app,session); h->datatype=datatype; h->state=SL_HOST_APP; return SL_OK;
}
sl_result sl_host_prepare_game(sl_host *h,uint64_t session,uint8_t datatype,unsigned player) {
    if(h->state!=SL_HOST_READ_ONLY || h->out_pending || h->awaiting_response ||
       !session || session==h->app.session || player>1 || h->game_prepared) return SL_BAD;
    h->prepared_session=session;h->datatype=datatype;h->local_player=player;h->game_prepared=true;
    return SL_OK;
}
bool sl_host_game_ready(const sl_host *h) {
    return h->state==SL_HOST_READ_ONLY && h->game_prepared && h->game_ready;
}
sl_result sl_host_arm_game(sl_host *h,uint64_t session,uint8_t datatype,unsigned player) {
    if(!sl_host_game_ready(h) || session!=h->prepared_session || datatype!=h->datatype || player!=h->local_player)
        return SL_BAD;
    sl_result r=sl_host_arm_app(h,session,datatype);
    if(r==SL_OK) { h->local_player=player; h->game_enabled=true; }
    return r;
}
sl_result sl_host_enable_semantic(sl_host *h){
    if(h->state!=SL_HOST_APP||!h->game_enabled||h->semantic_enabled)return SL_BAD;
    h->semantic_enabled=true;return SL_OK;
}
sl_result sl_host_take_semantic(sl_host *h,uint8_t *p,size_t *n){
    if(h->state!=SL_HOST_APP||!h->semantic_enabled)return SL_BAD;
    if(!h->semantic_count)return SL_WAIT;
    unsigned slot=h->semantic_head;
    memcpy(p,h->semantic_packet[slot],h->semantic_length[slot]);*n=h->semantic_length[slot];
    h->semantic_head=(uint8_t)((slot+1)%2);h->semantic_count--;return SL_OK;
}
sl_result sl_host_take_input(sl_host *h,uint8_t out[SL_UDP_MAX],size_t *len) {
    if(h->state!=SL_HOST_APP || !h->game_enabled) return SL_BAD;
    if(!h->input_pending) return SL_WAIT;
    memcpy(out,h->input_packet,h->input_length); *len=h->input_length; h->input_pending=false;
    return SL_OK;
}
sl_result sl_host_queue_app(sl_host *h,const uint8_t *p,size_t n) {
#ifdef SL_PARTY_HOST
    if(h->party_enabled)return SL_BAD;
#endif
    if(h->state!=SL_HOST_APP) return SL_BAD;
    if(h->out_pending || h->awaiting_response) return SL_WAIT;
    return sl_app_begin(&h->app,p,n);
}
#ifdef SL_PARTY_HOST
sl_result sl_host_prepare_party(sl_host *h,uint64_t session,uint8_t datatype,unsigned port,unsigned mask){
    uint8_t check[SL_PARTY_CART_WIRE],input[4]={0};
    if(h->state!=SL_HOST_READ_ONLY||h->out_pending||h->awaiting_response||h->game_prepared||session==h->app.session||
       !sl_party_cart_encode(check,session,port,mask,SL_PARTY_OFFER,1,input,sizeof input))return SL_BAD;
    h->party_prepared=h->game_prepared=true;h->prepared_session=session;h->datatype=datatype;
    h->party_port=(uint8_t)port;h->party_mask=(uint8_t)mask;return SL_OK;
}
sl_result sl_host_arm_party(sl_host *h,uint64_t session,uint8_t datatype,unsigned port,unsigned mask){
    if(!h->party_prepared||!sl_host_game_ready(h)||session!=h->prepared_session||datatype!=h->datatype||port!=h->party_port||mask!=h->party_mask)return SL_BAD;
    sl_result r=sl_host_arm_app(h,session,datatype);if(r==SL_OK)h->party_enabled=true;return r;
}
sl_result sl_host_take_party(sl_host *h,uint8_t out[SL_PARTY_CART_WIRE]){
    if(h->state!=SL_HOST_APP||!h->party_enabled)return SL_BAD;
    if(!h->party_count)return SL_WAIT;
    memcpy(out,h->party_packets[h->party_head],SL_PARTY_CART_WIRE);
    h->party_head=(uint8_t)((h->party_head+1)%2);h->party_count--;return SL_OK;
}
sl_result sl_host_queue_party(sl_host *h,const uint8_t packet[SL_PARTY_CART_WIRE]){
    if(h->state!=SL_HOST_APP||!h->party_enabled)return SL_BAD;
    if(h->out_pending||h->awaiting_response||h->party_tx_pending)return SL_WAIT;
    unsigned kind;uint32_t tick;const uint8_t *payload;
    if(!sl_party_cart_decode(packet,SL_PARTY_CART_WIRE,h->app.session,h->party_port,h->party_mask,&kind,&tick,&payload)||
       (kind!=SL_PARTY_BUNDLE&&kind!=SL_PARTY_END))return SL_BAD;
    memcpy(h->party_tx,packet,SL_PARTY_CART_WIRE);h->party_tx_pending=true;return SL_OK;
}
#endif
void sl_host_detach(sl_host *h) { (void)fault(h); h->state=SL_HOST_OFFLINE; }
