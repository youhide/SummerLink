#include "summerlink.h"
#include <string.h>

static uint32_t be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}
static void put32(uint8_t *p, uint32_t v) {
    p[0]=(uint8_t)(v>>24); p[1]=(uint8_t)(v>>16); p[2]=(uint8_t)(v>>8); p[3]=(uint8_t)v;
}
void sl_reset(sl_stream *s) { memset(s, 0, sizeof *s); }
static sl_result fail(sl_stream *s) { s->poisoned=true; return SL_BAD; }
void sl_timeout(sl_stream *s) { s->poisoned=true; }
sl_result sl_query(sl_stream *s, uint8_t cmd, uint8_t out[12]) {
    if (s->poisoned || (cmd!='v' && cmd!='V')) return SL_BAD;
    if (s->active) return SL_WAIT;
    memset(out,0,12); memcpy(out,"CMD",3); out[3]=cmd;
    s->active=true; s->pending=cmd; return SL_OK;
}
static bool kind(const uint8_t *p, sl_kind *k) {
    if (!memcmp(p,"CMP",3)) *k=SL_CMP;
    else if (!memcmp(p,"ERR",3)) *k=SL_ERR;
    else if (!memcmp(p,"PKT",3)) *k=SL_PKT;
    else return false;
    return true;
}
static sl_result deliver(sl_stream *s, sl_frame_fn cb, void *ctx) {
    sl_kind k;
    if (!kind(s->header,&k)) return fail(s);
    uint8_t id=s->header[3];
    if (k!=SL_PKT) {
        if (!s->active || id!=s->pending) return fail(s);
        if (k==SL_CMP && ((id=='v' && (s->len!=4 || memcmp(s->payload,"SCv2",4))) ||
                           (id=='V' && s->len!=8))) return fail(s);
        s->active=false;
    } else if (id=='U') {
        if (s->len<4 || (be32(s->payload)&0xffffffu)!=s->len-4) return fail(s);
    }
    if (!cb(ctx,k,id,s->payload,s->len)) return fail(s);
    s->used=s->received=s->len=0;
    return SL_OK;
}
sl_result sl_feed(sl_stream *s, const uint8_t *p, size_t n, sl_frame_fn cb, void *ctx) {
    if (s->poisoned) return SL_BAD;
    while (n) {
        if (s->used<8) {
            s->header[s->used++]=*p++; --n;
            if (s->used==8) {
                sl_kind k;
                if (!kind(s->header,&k)) return fail(s);
                s->len=be32(s->header+4);
                if (s->len>SL_MAX_PAYLOAD) return fail(s);
                if (!s->len && deliver(s,cb,ctx)!=SL_OK) return SL_BAD;
            }
        } else {
            s->payload[s->received++]=*p++; --n;
            if (s->received==s->len && deliver(s,cb,ctx)!=SL_OK) return SL_BAD;
        }
    }
    return SL_OK;
}
sl_result sl_ftdi_in(sl_stream *s, const uint8_t *p, size_t n, size_t mps, sl_frame_fn cb, void *ctx) {
    if (s->poisoned || (mps!=8 && mps!=16 && mps!=32 && mps!=64 && mps!=512)) return fail(s);
    while (n) {
        size_t packet=n<mps?n:mps;
        if (packet<2 || (p[1]&0x1e)) return fail(s);
        if (sl_feed(s,p+2,packet-2,cb,ctx)!=SL_OK) return SL_BAD;
        p+=packet; n-=packet;
    }
    return SL_OK;
}
void sl_lockstep_init(sl_lockstep *s, uint64_t session) {
    memset(s,0,sizeof *s); s->session=session;
}
static bool same(sl_input a, sl_input b) {
    return a.buttons==b.buttons && a.x==b.x && a.y==b.y;
}
sl_result sl_put(sl_lockstep *s, unsigned player, uint32_t frame, sl_input input) {
    if (s->failed || player>1 || frame==UINT32_MAX) return SL_BAD;
    if (frame<s->next) return SL_STALE;
    if (frame-s->next>=SL_WINDOW) return SL_WAIT;
    sl_slot *slot=&s->slots[frame%SL_WINDOW]; uint8_t bit=(uint8_t)(1u<<player);
    if (slot->present && slot->frame!=frame) { s->failed=true; return SL_BAD; }
    if (slot->present&bit) {
        if (!same(slot->input[player],input)) { s->failed=true; return SL_CONFLICT; }
    } else {
        slot->frame=frame; slot->input[player]=input; slot->present|=bit;
    }
    return SL_OK;
}
sl_result sl_take(sl_lockstep *s, sl_input out[2]) {
    if (s->failed || s->next==UINT32_MAX) return SL_BAD;
    sl_slot *slot=&s->slots[s->next%SL_WINDOW];
    if (slot->present!=3 || slot->frame!=s->next) return SL_WAIT;
    out[0]=slot->input[0]; out[1]=slot->input[1]; slot->present=0; ++s->next; return SL_OK;
}
size_t sl_encode_progress(uint8_t out[SL_UDP_MAX], uint64_t sid, unsigned player, uint32_t start,uint32_t progress,const sl_input *in, size_t n) {
    if (player>1 || !n || n>SL_WINDOW || n>UINT32_MAX-start || progress>start+n) return 0;
    memcpy(out,SL_INPUT_MAGIC,4); put32(out+4,(uint32_t)(sid>>32)); put32(out+8,(uint32_t)sid);
    out[12]=(uint8_t)player; out[13]=(uint8_t)n; put32(out+14,start);put32(out+18,progress);
    for (size_t i=0;i<n;++i) {
        uint8_t *p=out+SL_INPUT_HEADER+4*i;
        p[0]=(uint8_t)(in[i].buttons>>8); p[1]=(uint8_t)in[i].buttons;
        p[2]=(uint8_t)in[i].x; p[3]=(uint8_t)in[i].y;
    }
    return SL_INPUT_HEADER+4*n;
}
size_t sl_encode(uint8_t out[SL_UDP_MAX],uint64_t sid,unsigned player,uint32_t start,const sl_input *in,size_t n) {
    return sl_encode_progress(out,sid,player,start,0,in,n);
}
sl_result sl_decode_inputs(uint64_t session,unsigned expected,const uint8_t *p,size_t n,sl_input_packet *out) {
    if (n<SL_INPUT_HEADER || expected>1 || memcmp(p,SL_INPUT_MAGIC,4) ||
        p[12]!=expected || !p[13] || p[13]>SL_WINDOW || n!=SL_INPUT_HEADER+4u*p[13]) return SL_BAD;
    if ((((uint64_t)be32(p+4)<<32)|be32(p+8))!=session) return SL_STALE;
    uint32_t start=be32(p+14),progress=be32(p+18);
    if (p[13]>UINT32_MAX-start || progress>start+p[13]) return SL_BAD;
    sl_input_packet packet={.first=start,.progress=progress,.count=p[13],.player=p[12]};
    for (size_t i=0;i<p[13];++i) {
        const uint8_t *q=p+SL_INPUT_HEADER+4*i;
        int x=q[2], y=q[3]; if (x>127) x-=256; if (y>127) y-=256;
        packet.input[i]=(sl_input){(uint16_t)((q[0]<<8)|q[1]),(int8_t)x,(int8_t)y};
    }
    *out=packet; return SL_OK;
}
sl_result sl_receive(sl_lockstep *s, unsigned expected, const uint8_t *p, size_t n) {
    if(s->failed) return SL_BAD;
    sl_input_packet packet;
    sl_result result=sl_decode_inputs(s->session,expected,p,n,&packet);
    if(result!=SL_OK) return result;
    for (size_t i=0;i<packet.count;++i) {
        sl_result r=sl_put(s,expected,packet.first+(uint32_t)i,packet.input[i]);
        if (r==SL_BAD || r==SL_CONFLICT) return r;
    }
    return SL_OK;
}
