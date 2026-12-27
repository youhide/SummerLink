#include "lan.h"
#include <string.h>

static bool input_same(sl_input a,sl_input b) {
    return a.buttons==b.buttons && a.x==b.x && a.y==b.y;
}
static bool observe_time(sl_lan *s,uint64_t now) {
    if(s->failed || now<s->last_time) {s->failed=true;return false;}
    s->last_time=now;return true;
}
sl_result sl_lan_init(sl_lan *s,uint64_t session,unsigned local,uint64_t now) {
    if(!session || local>1) return SL_BAD;
    memset(s,0,sizeof *s);s->session=session;s->remote_player=1-local;
    s->last_progress=s->last_time=now;return SL_OK;
}
sl_result sl_lan_receive(sl_lan *s,const uint8_t *p,size_t n,uint64_t now) {
    if(!observe_time(s,now)) return SL_BAD;
    sl_input_packet packet;
    sl_result r=sl_decode_inputs(s->session,s->remote_player,p,n,&packet);
    if(r!=SL_OK) return r;
    uint32_t end=packet.first+packet.count-1;
    /* A cooperating game starts at frame zero. Drop implausible jumps rather
       than allowing a datagram to evict the entire history. */
    if((!s->have_input && end>=SL_WINDOW) ||
       (s->have_input && end>s->highest && end-s->highest>SL_WINDOW)) return SL_WAIT;
    uint32_t latest=s->have_input && s->highest>end?s->highest:end;
    uint32_t oldest=latest>=SL_WINDOW-1?latest-(SL_WINDOW-1):0;
    /* Validate live overlapping data before mutating any slot. */
    for(unsigned i=0;i<packet.count;i++) {
        uint32_t f=packet.first+i;
        const sl_lan_sample *slot=&s->samples[f%SL_WINDOW];
        if(s->have_input && (s->highest<SL_WINDOW-1 || f>=s->highest-(SL_WINDOW-1)) &&
           slot->valid && slot->frame==f && !input_same(slot->input,packet.input[i])) {
            s->failed=true; return SL_CONFLICT;
        }
    }
    bool changed=false;
    for(unsigned i=0;i<packet.count;i++) {
        uint32_t f=packet.first+i;
        if(f<oldest) continue;
        sl_lan_sample *slot=&s->samples[f%SL_WINDOW];
        if(!slot->valid || slot->frame!=f) {
            *slot=(sl_lan_sample){.frame=f,.input=packet.input[i],.valid=true}; changed=true;
        }
    }
    if(!s->have_input || latest>s->highest) changed=true;
    s->highest=latest;s->have_input=true;
    if(packet.progress>s->peer_progress) {
        s->peer_progress=packet.progress;changed=true;s->last_progress=now;
    }
    if(changed)s->dirty=true;
    return changed?SL_OK:SL_STALE;
}
sl_result sl_lan_next(sl_lan *s,uint64_t now,uint32_t resend,uint8_t out[SL_UDP_MAX],size_t *len) {
    if(!observe_time(s,now) || !resend) return SL_BAD;
    if(!s->have_input || (!s->dirty && s->sent && now-s->last_sent<resend)) return SL_WAIT;
    uint32_t first=s->highest; unsigned count=1;
    while(first>0 && count<SL_WINDOW) {
        uint32_t prev=first-1; const sl_lan_sample *slot=&s->samples[prev%SL_WINDOW];
        if(!slot->valid || slot->frame!=prev) break;
        first=prev;++count;
    }
    sl_input in[SL_WINDOW];
    for(unsigned i=0;i<count;i++) in[i]=s->samples[(first+i)%SL_WINDOW].input;
    *len=sl_encode_progress(out,s->session,s->remote_player,first,s->peer_progress,in,count);
    return *len?SL_OK:SL_BAD;
}
void sl_lan_sent(sl_lan *s,uint64_t now) {
    if(!observe_time(s,now)) return;
    s->dirty=false;s->sent=true;s->last_sent=now;
}
bool sl_lan_expired(sl_lan *s,uint64_t now,uint32_t idle) {
    if(!observe_time(s,now) || !idle) return true;
    if(now-s->last_progress>=idle) {s->failed=true;return true;}
    return false;
}
