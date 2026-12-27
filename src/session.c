#include "session.h"
#include <string.h>
#include <limits.h>

static sl_result hs_fail(sl_handshake *s) {
    s->state=SL_HS_FAILED; s->outstanding=false; return SL_BAD;
}
void sl_hs_init(sl_handshake *s) { memset(s,0,sizeof *s); }
sl_result sl_hs_start(sl_handshake *s,uint16_t index,uint64_t now,uint32_t timeout) {
    if (!index || !timeout || UINT64_MAX-now<timeout ||
        s->outstanding || (s->state!=SL_HS_IDLE && s->state!=SL_HS_FAILED && s->state!=SL_HS_READY && s->state!=SL_HS_ACTIVE)) return SL_BAD;
    s->interface_index=index; s->deadline=now+timeout; s->last_time=now;
    s->state=SL_HS_DTR_HIGH; s->next_poll=now; return SL_OK;
}
static bool hs_time(sl_handshake *s,uint64_t now) {
    if (now<s->last_time || now>=s->deadline) { hs_fail(s); return false; }
    s->last_time=now; return true;
}
sl_result sl_hs_next(sl_handshake *s,uint64_t now,sl_hs_op *op) {
    if (s->state==SL_HS_READY || s->state==SL_HS_ACTIVE) return SL_WAIT;
    if (s->state==SL_HS_IDLE || s->state==SL_HS_FAILED || !hs_time(s,now)) return SL_BAD;
    if (s->outstanding || now<s->next_poll) return SL_WAIT;
    if (s->token==UINT64_MAX) return hs_fail(s);
    *op=(sl_hs_op){.token=++s->token,.request_type=0x40,.index=s->interface_index};
    switch(s->state) {
    case SL_HS_DTR_HIGH: op->request=1; op->value=0x0101; break;
    case SL_HS_DTR_LOW: op->request=1; op->value=0x0100; break;
    case SL_HS_WAIT_HIGH:
    case SL_HS_WAIT_LOW: op->request_type=0xc0; op->request=5; op->length=2; break;
    case SL_HS_PURGE_RX: op->request=0; op->value=1; break;
    case SL_HS_PURGE_TX: op->request=0; op->value=2; break;
    case SL_HS_LOCAL_PURGE: op->local_purge=true; break;
    default: return hs_fail(s);
    }
    s->outstanding=true; return SL_OK;
}
sl_result sl_hs_complete(sl_handshake *s,uint64_t token,uint64_t now,bool ok,const uint8_t *p,size_t n) {
    if (!s->outstanding || token!=s->token) return SL_STALE;
    if (!hs_time(s,now) || !ok) return hs_fail(s);
    s->outstanding=false;
    if (s->state==SL_HS_WAIT_HIGH || s->state==SL_HS_WAIT_LOW) {
        if (n!=2 || !p || (p[1]&0x1e)) return hs_fail(s);
        bool dsr=(p[0]&0x20)!=0;
        if (s->state==SL_HS_WAIT_HIGH && dsr) s->state=SL_HS_PURGE_RX;
        else if (s->state==SL_HS_WAIT_LOW && !dsr) s->state=SL_HS_READY;
        else {
            if (now==UINT64_MAX) return hs_fail(s);
            s->next_poll=now+1; return SL_OK;
        }
    } else {
        if (n) return hs_fail(s);
        switch(s->state) {
        case SL_HS_DTR_HIGH: s->state=SL_HS_WAIT_HIGH; break;
        case SL_HS_PURGE_RX: s->state=SL_HS_PURGE_TX; break;
        case SL_HS_PURGE_TX: s->state=SL_HS_LOCAL_PURGE; break;
        case SL_HS_LOCAL_PURGE: s->state=SL_HS_DTR_LOW; break;
        case SL_HS_DTR_LOW: s->state=SL_HS_WAIT_LOW; break;
        default: return hs_fail(s);
        }
    }
    s->next_poll=now; return SL_OK;
}
void sl_hs_disconnect(sl_handshake *s) { (void)hs_fail(s); }
sl_result sl_hs_enable_stream(sl_handshake *s,sl_stream *stream) {
    if (s->state!=SL_HS_READY || s->outstanding) return SL_BAD;
    sl_reset(stream); s->state=SL_HS_ACTIVE; return SL_OK;
}

static void put32(uint8_t *p,uint32_t v) {
    p[0]=(uint8_t)(v>>24); p[1]=(uint8_t)(v>>16); p[2]=(uint8_t)(v>>8); p[3]=(uint8_t)v;
}
static uint32_t get32(const uint8_t *p) {
    return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];
}
static void header(uint8_t *p,uint64_t session,uint32_t seq,uint8_t type,size_t n) {
    memcpy(p,"SLA1",4); put32(p+4,(uint32_t)(session>>32)); put32(p+8,(uint32_t)session);
    put32(p+12,seq); p[16]=type; p[17]=(uint8_t)n;
}
static sl_result parse(const uint8_t *p,size_t n,uint64_t session,uint8_t type) {
    if (n<SL_APP_HEADER || memcmp(p,"SLA1",4) || p[16]!=type || p[17]>SL_APP_MAX ||
        n!=SL_APP_HEADER+(size_t)p[17] || get32(p+12)==UINT32_MAX) return SL_BAD;
    if (((uint64_t)get32(p+4)<<32 | get32(p+8))!=session) return SL_STALE;
    return SL_OK;
}
void sl_app_sender_init(sl_app_sender *s,uint64_t session) { memset(s,0,sizeof *s); s->session=session; }
void sl_app_receiver_init(sl_app_receiver *s,uint64_t session) { memset(s,0,sizeof *s); s->session=session; }
sl_result sl_app_begin(sl_app_sender *s,const uint8_t *p,size_t n) {
    if (!n || n>SL_APP_MAX || !p || s->sequence==UINT32_MAX) return SL_BAD;
    if (s->status!=SL_APP_IDLE) return SL_WAIT;
    header(s->packet,s->session,s->sequence,1,n); memcpy(s->packet+SL_APP_HEADER,p,n);
    s->length=SL_APP_HEADER+n; s->tries=0; s->deadline=0; s->status=SL_APP_PENDING;
    return SL_OK;
}
sl_result sl_app_send_due(sl_app_sender *s,uint64_t now,uint32_t retry,const uint8_t **p,size_t *n) {
    if (!retry || UINT64_MAX-now<retry || s->status==SL_APP_UNCERTAIN) return SL_BAD;
    if (s->status!=SL_APP_PENDING || (s->tries && now<s->deadline)) return SL_WAIT;
    if (s->tries==SL_APP_TRIES) { s->status=SL_APP_UNCERTAIN; return SL_BAD; }
    ++s->tries; s->deadline=now+retry; *p=s->packet; *n=s->length; return SL_OK;
}
sl_result sl_app_ack(sl_app_sender *s,const uint8_t *p,size_t n) {
    sl_result r=parse(p,n,s->session,2);
    if (r!=SL_OK) return r;
    if (p[17]) return SL_BAD;
    if (s->status!=SL_APP_PENDING || !s->tries || get32(p+12)!=s->sequence) return SL_STALE;
    ++s->sequence; s->status=SL_APP_IDLE; return SL_OK;
}
void sl_app_disconnect(sl_app_sender *s) {
    if (s->status==SL_APP_PENDING) s->status=SL_APP_UNCERTAIN;
}
sl_result sl_app_receive(sl_app_receiver *s,const uint8_t *p,size_t n,sl_app_commit_fn commit,void *ctx,uint8_t ack[SL_APP_HEADER]) {
    if (s->failed) return SL_BAD;
    sl_result r=parse(p,n,s->session,1); if (r!=SL_OK) return r;
    uint32_t seq=get32(p+12); size_t len=p[17]; const uint8_t *payload=p+SL_APP_HEADER;
    if (!len) return SL_BAD;
    if (seq==s->next) {
        if (!commit(ctx,payload,len)) { s->failed=true; return SL_BAD; }
        memcpy(s->last,payload,len); s->last_len=len; ++s->next;
    } else if (s->next && seq==s->next-1) {
        if (len!=s->last_len || memcmp(payload,s->last,len)) { s->failed=true; return SL_CONFLICT; }
    } else return seq<s->next?SL_STALE:SL_WAIT;
    header(ack,s->session,seq,2,0); return SL_OK;
}
