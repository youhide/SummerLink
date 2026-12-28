#include "party_bridge.h"
#include "provision.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static const char digits[]="0123456789abcdef";
static void hex(char *out,const uint8_t *p,size_t n){for(size_t i=0;i<n;i++){out[i*2]=digits[p[i]>>4];out[i*2+1]=digits[p[i]&15];}out[n*2]=0;}
static int nibble(uint8_t c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:-1;}
static bool unhex(const uint8_t *p,uint8_t *out,size_t n){for(size_t i=0;i<n;i++){int a=nibble(p[i*2]),b=nibble(p[i*2+1]);if(a<0||b<0)return false;out[i]=(uint8_t)(a*16+b);}return true;}
static void put32(uint8_t *p,uint32_t n){for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(n>>(24-8*i));}
static uint32_t get32(const uint8_t *p){uint32_t v=0;for(unsigned i=0;i<4;i++)v=v<<8|p[i];return v;}
static size_t payload_size(unsigned kind){
    switch(kind){case SL_PARTY_OFFER:return 4;case SL_PARTY_BUNDLE:return 16;
        case SL_PARTY_RECEIPT:case SL_PARTY_TERMINAL:return 28;case SL_PARTY_END:return 0;default:return 29;}
}
static bool mask_valid(unsigned port,unsigned mask){unsigned count=0;for(unsigned i=0;i<4;i++)count+=(mask>>i)&1u;
    return port<4&&mask<=15&&count>=2&&(mask&(1u<<port));}
bool sl_party_cart_encode(uint8_t out[SL_PARTY_CART_WIRE],uint64_t session,unsigned port,
    unsigned mask,unsigned kind,uint32_t tick,const uint8_t *payload,size_t len){
    if(!out||!session||!mask_valid(port,mask)||!tick||len>28||len!=payload_size(kind)||(len&&!payload))return false;
    memset(out,0,SL_PARTY_CART_WIRE);memcpy(out,"SLP4",4);out[4]=(uint8_t)kind;out[5]=(uint8_t)port;out[6]=(uint8_t)mask;
    put32(out+8,(uint32_t)(session>>32));put32(out+12,(uint32_t)session);put32(out+16,tick);
    if(len)memcpy(out+20,payload,len);
    return true;
}
bool sl_party_cart_decode(const uint8_t *p,size_t n,uint64_t session,unsigned port,
    unsigned mask,unsigned *kind,uint32_t *tick,const uint8_t **payload){
    if(!p||n!=SL_PARTY_CART_WIRE||!session||!mask_valid(port,mask)||memcmp(p,"SLP4",4)||p[5]!=port||p[6]!=mask||p[7]||
        get32(p+8)!=(uint32_t)(session>>32)||get32(p+12)!=(uint32_t)session||!get32(p+16))return false;
    size_t len=payload_size(p[4]);if(len>28)return false;
    for(size_t i=20+len;i<n;i++)if(p[i])return false;
    *kind=p[4];*tick=get32(p+16);*payload=p+20;return true;
}
void sl_party_bridge_clear(sl_party_bridge *s){sl_party_secure_clear(&s->secure);sl_secure_clear(s,sizeof *s);s->failed=true;}
static sl_result fail(sl_party_bridge *s){sl_party_bridge_clear(s);return SL_BAD;}
static bool time_ok(sl_party_bridge *s,uint64_t now){if(s->failed||now<s->last_time||(!s->done&&now>=s->deadline))return false;s->last_time=now;return true;}
static bool progress(sl_party_bridge *s,uint64_t now){if(now>UINT64_MAX-5000)return false;s->deadline=now+5000;return true;}
sl_result sl_party_bridge_init(sl_party_bridge *s,const sl_crypto *crypto,const sl_gcm *gcm,
    uint64_t session,unsigned role,unsigned port,unsigned mask,uint32_t total,
    const uint8_t key[32],const uint8_t nonce[16],uint64_t now){
    memset(s,0,sizeof *s);s->last_time=now;
    unsigned count=0;for(unsigned i=0;i<4;i++)count+=(mask>>i)&1u;
    if(!mask_valid(port,mask)||role>=count||!total||total>3600||now>UINT64_MAX-60000||
       !sl_party_game_init(&s->game,(uint8_t)mask)||sl_party_secure_init(&s->secure,crypto,gcm,session,role,key,nonce)!=SL_OK)return fail(s);
    s->deadline=now+60000;s->port=(uint8_t)port;s->mask=(uint8_t)mask;s->total=total;return SL_OK;
}
sl_result sl_party_bridge_local(sl_party_bridge *s,const uint8_t *p,size_t n,uint64_t now){
    if(!time_ok(s,now))return fail(s);
    unsigned kind;uint32_t tick;const uint8_t *data;
    if(!sl_party_cart_decode(p,n,s->secure.session,s->port,s->mask,&kind,&tick,&data))return fail(s);
    if(kind==SL_PARTY_OFFER){
        if(tick==s->game.tick&&tick>0)return !memcmp(data,s->last_vector+4*s->port,4)?SL_STALE:fail(s);
        if(s->done||tick!=s->game.tick+1||tick>s->total)return fail(s);
        if(s->offered)return !memcmp(data,s->local,4)?SL_STALE:fail(s);
        memcpy(s->local,data,4);s->offered=true;return SL_OK;
    }
    if(kind==SL_PARTY_RECEIPT){
        if(tick==s->game.tick&&tick>0)return !memcmp(data,s->snapshot,28)?SL_STALE:fail(s);
        if(!s->bundle||!s->delivered||tick!=s->game.tick+1)return fail(s);
        sl_party_game candidate=s->game;uint8_t snap[28];
        if(!sl_party_game_step(&candidate,tick,s->vector))return fail(s);
        sl_party_game_snapshot(&candidate,snap);
        if(memcmp(snap,data,28)||!progress(s,now))return fail(s);
        s->game=candidate;memcpy(s->snapshot,snap,28);memcpy(s->last_vector,s->vector,16);
        s->offered=s->bundle=s->delivered=false;s->ack_toggle=false;s->next_send=now;
        return SL_OK;
    }
    if(kind==SL_PARTY_TERMINAL&&s->terminal_pending&&s->delivered&&tick==s->total&&tick==s->game.tick&&!memcmp(data,s->snapshot,28)){
        s->done=true;return SL_OK;
    }
    return fail(s);
}
static int prefix(const sl_party_bridge *s,char *out,size_t cap,const char *kind,uint32_t tick){
    return snprintf(out,cap,"SLP1 %s %016" PRIx64 " %u %08" PRIx32 " %02x ",kind,s->secure.session,s->secure.role,tick,s->mask);
}
static bool authenticate(const sl_party_bridge *s,const uint8_t *p,size_t n,size_t *body){
    if(n<65||n>SL_PARTY_TEXT_MAX||p[n-65]!=' ')return false;
    *body=n-65;uint8_t expected[32],tag[32];
    bool ok=unhex(p+*body+1,tag,32)&&s->secure.crypto.hmac(s->secure.key,p,*body,expected)&&s->secure.crypto.equal(tag,expected,32);
    sl_secure_clear(tag,sizeof tag);sl_secure_clear(expected,sizeof expected);return ok;
}
sl_result sl_party_bridge_receive(sl_party_bridge *s,const uint8_t *p,size_t n,uint64_t now){
    if(!time_ok(s,now))return fail(s);
    uint8_t raw[SL_PARTY_TEXT_MAX],vec[16];size_t len,body;
    sl_result r=sl_party_secure_receive(&s->secure,p,n,raw,&len);
    if(s->secure.failed)return fail(s);
    if(r!=SL_OK)return SL_WAIT;
    if(!authenticate(s,raw,len,&body))return fail(s);
    char pre[100];int count;
    if(s->game.tick>0){
        count=prefix(s,pre,sizeof pre,"bundle",s->game.tick);
        if(count>0&&body==(size_t)count+32&&!memcmp(raw,pre,(size_t)count)){
            return unhex(raw+count,vec,16)&&!memcmp(vec,s->last_vector,16)?SL_STALE:fail(s);
        }
    }
    if(s->game.tick==s->total){
        count=prefix(s,pre,sizeof pre,"done",s->total);
        if(count<0||body!=(size_t)count+32||memcmp(raw,pre,(size_t)count)||!unhex(raw+count,vec,16)||memcmp(vec,s->last_vector,16))return SL_STALE;
        if(!s->terminal_pending){s->delivery_pending=s->terminal_pending=true;s->delivered=false;if(!progress(s,now))return fail(s);}
        return SL_OK;
    }
    count=prefix(s,pre,sizeof pre,"bundle",s->game.tick+1);
    if(count<0||body!=(size_t)count+32||memcmp(raw,pre,(size_t)count))return SL_STALE;
    if(!unhex(raw+count,vec,16)||!s->offered||memcmp(vec+4*s->port,s->local,4))return fail(s);
    for(unsigned pidx=0;pidx<4;pidx++)if(!(s->mask&(1u<<pidx))&&(vec[4*pidx]||vec[4*pidx+1]||vec[4*pidx+2]||vec[4*pidx+3]))return fail(s);
    if(s->bundle)return !memcmp(vec,s->vector,16)?SL_STALE:fail(s);
    memcpy(s->vector,vec,16);s->bundle=s->delivery_pending=true;
    return progress(s,now)?SL_OK:fail(s);
}
static size_t signed_packet(sl_party_bridge *s,const char *kind,uint32_t tick,const uint8_t *data,size_t n,uint8_t out[SL_PARTY_TEXT_MAX]){
    int count=prefix(s,(char*)out,SL_PARTY_TEXT_MAX,kind,tick);if(count<0||(size_t)count+n*2+65>=SL_PARTY_TEXT_MAX)return 0;
    hex((char*)out+count,data,n);size_t body=(size_t)count+n*2;
    uint8_t tag[32];if(!s->secure.crypto.hmac(s->secure.key,out,body,tag))return 0;
    out[body]=' ';hex((char*)out+body+1,tag,32);sl_secure_clear(tag,sizeof tag);return body+65;
}
sl_result sl_party_bridge_tick(sl_party_bridge *s,uint64_t now,uint8_t out[SL_PARTY_SECURE_MAX],size_t *len){
    *len=0;if(!time_ok(s,now))return fail(s);
    if(s->done||now<s->next_send)return SL_WAIT;
    if(now>UINT64_MAX-25)return fail(s);
    s->next_send=now+25;
    if(!s->secure.ready)return sl_party_secure_control(&s->secure,out,len);
    uint8_t raw[SL_PARTY_TEXT_MAX];size_t n=0;
    if(s->game.tick>0&&(s->ack_toggle||!s->offered||s->bundle||s->game.tick==s->total)){
        n=signed_packet(s,"ack",s->game.tick,s->last_vector,16,raw);s->ack_toggle=false;
    }else if(s->offered&&!s->bundle){
        n=signed_packet(s,"input",s->game.tick+1,s->local,4,raw);s->ack_toggle=true;
    }else return SL_WAIT;
    return n?sl_party_secure_seal(&s->secure,raw,n,out,len):fail(s);
}
sl_result sl_party_bridge_delivery(sl_party_bridge *s,uint8_t out[SL_PARTY_CART_WIRE]){
    if(s->failed)return SL_BAD;
    if(!s->delivery_pending)return SL_WAIT;
    return sl_party_cart_encode(out,s->secure.session,s->port,s->mask,
        s->terminal_pending?SL_PARTY_END:SL_PARTY_BUNDLE,s->terminal_pending?s->total:s->game.tick+1,
        s->terminal_pending?NULL:s->vector,s->terminal_pending?0:16)?SL_OK:fail(s);
}
void sl_party_bridge_delivered(sl_party_bridge *s){if(s->delivery_pending){s->delivery_pending=false;s->delivered=true;}}
