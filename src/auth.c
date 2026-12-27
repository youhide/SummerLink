#include "auth.h"
#include "provision.h"
#include <string.h>
_Static_assert((unsigned)SL_UDP_MAX<=UINT8_MAX,"authenticated input length fits wire byte");

enum { HELLO=1,PROOF=2,INPUT=3,HELLO_MS=250,PROOF_MS=50 };
static const uint8_t zero_nonce[SL_AUTH_NONCE]={0};
static void put64(uint8_t *p,uint64_t x) {
    for(unsigned i=0;i<8;i++)p[i]=(uint8_t)(x>>(56-8*i));
}
static uint64_t get64(const uint8_t *p) {
    uint64_t x=0;for(unsigned i=0;i<8;i++)x=(x<<8)|p[i];return x;
}
static sl_result fail(sl_auth *s) {
    sl_secure_clear(s->key,sizeof s->key);s->failed=true;return SL_BAD;
}
static bool observe(sl_auth *s,uint64_t now) {
    if(s->failed || now<s->last_time){(void)fail(s);return false;}
    s->last_time=now;return true;
}
static bool random_key(const uint8_t *p) {
    /* Reject degenerate all-equal secrets; entropy must come from a CSPRNG. */
    uint8_t variation=0;for(unsigned i=1;i<SL_AUTH_KEY;i++)variation|=p[i]^p[0];
    return variation!=0;
}
sl_result sl_auth_init(sl_auth *s,const sl_crypto *crypto,uint64_t session,unsigned player,
                       const uint8_t key[SL_AUTH_KEY],const uint8_t nonce[SL_AUTH_NONCE],uint64_t now) {
    sl_secure_clear(s,sizeof *s);
    if(!crypto || !crypto->hmac || !crypto->equal || !key || !nonce || !session || player>1 ||
        !random_key(key) || !memcmp(nonce,zero_nonce,sizeof zero_nonce)) return fail(s);
    s->crypto=*crypto;s->session=session;s->player=player;s->started=s->last_time=now;
    memcpy(s->key,key,SL_AUTH_KEY);memcpy(s->nonce,nonce,SL_AUTH_NONCE);return SL_OK;
}
void sl_auth_clear(sl_auth *s) {sl_secure_clear(s,sizeof *s);s->failed=true;}
static sl_result packet(sl_auth *s,uint8_t kind,uint64_t seq,const uint8_t target[SL_AUTH_NONCE],
                        const uint8_t *p,size_t n,uint8_t out[SL_AUTH_MAX],size_t *len) {
    memcpy(out,SL_AUTH_MAGIC,4);out[4]=kind;out[5]=(uint8_t)s->player;out[6]=(uint8_t)n;out[7]=0;
    put64(out+8,s->session);put64(out+16,seq);
    memcpy(out+24,s->nonce,SL_AUTH_NONCE);memcpy(out+40,target,SL_AUTH_NONCE);
    if(n)memcpy(out+SL_AUTH_HEADER,p,n);
    size_t plain=SL_AUTH_HEADER+n;
    if(!s->crypto.hmac(s->key,out,plain,out+plain))return fail(s);
    *len=plain+SL_AUTH_TAG;return SL_OK;
}
sl_result sl_auth_control(sl_auth *s,uint64_t now,uint8_t out[SL_AUTH_MAX],size_t *len) {
    if(!observe(s,now))return SL_BAD;
    if(s->proof_pending && now>=s->next_proof) {
        if(UINT64_MAX-now<PROOF_MS)return fail(s);
        s->next_proof=now+PROOF_MS;s->proof_pending=false;
        return packet(s,PROOF,0,s->established?s->peer:s->candidate,NULL,0,out,len);
    }
    if(!s->established&&now>=s->next_hello) {
        if(UINT64_MAX-now<HELLO_MS)return fail(s);
        s->next_hello=now+HELLO_MS;
        return packet(s,HELLO,0,zero_nonce,NULL,0,out,len);
    }
    return SL_WAIT;
}
sl_result sl_auth_input(sl_auth *s,uint64_t now,const uint8_t *p,size_t n,uint8_t out[SL_AUTH_MAX],size_t *len) {
    if(!observe(s,now))return SL_BAD;
    if(!s->established)return SL_WAIT;
    sl_input_packet parsed;
    if(sl_decode_inputs(s->session,s->player,p,n,&parsed)!=SL_OK)return SL_BAD;
    if(s->tx_seq==UINT64_MAX-1)return fail(s); /* Never wrap or use the terminal counter. */
    return packet(s,INPUT,++s->tx_seq,s->peer,p,n,out,len);
}
static bool nonce_valid(const sl_auth *s,const uint8_t *n) {
    return memcmp(n,zero_nonce,SL_AUTH_NONCE)!=0 && memcmp(n,s->nonce,SL_AUTH_NONCE)!=0;
}
static bool replay_accept(sl_auth *s,uint64_t seq) {
    if(!seq||seq==UINT64_MAX)return false;
    if(seq>s->rx_high) {
        uint64_t diff=seq-s->rx_high;
        s->rx_seen=diff>=SL_AUTH_REPLAY?UINT64_C(1):(s->rx_seen<<diff)|1u;
        s->rx_high=seq;return true;
    }
    uint64_t age=s->rx_high-seq;
    if(age>=SL_AUTH_REPLAY)return false;
    uint64_t bit=UINT64_C(1)<<age;
    if(s->rx_seen&bit)return false;
    s->rx_seen|=bit;return true;
}
sl_result sl_auth_receive(sl_auth *s,uint64_t now,const uint8_t *p,size_t n,uint8_t out[SL_UDP_MAX],size_t *len) {
    *len=0;
    if(!observe(s,now))return SL_BAD;
    if(n<SL_AUTH_HEADER+SL_AUTH_TAG || n>SL_AUTH_MAX || memcmp(p,SL_AUTH_MAGIC,4) || p[7] ||
       p[6]>SL_UDP_MAX || n!=SL_AUTH_HEADER+(size_t)p[6]+SL_AUTH_TAG)return SL_BAD;
    if(p[5]!=1-s->player || get64(p+8)!=s->session)return SL_STALE;
    uint8_t kind=p[4];uint64_t seq=get64(p+16);
    if((kind==HELLO||kind==PROOF)?(seq||p[6]):(kind!=INPUT||!seq||seq==UINT64_MAX||!p[6]))
        return SL_BAD;
    const uint8_t *remote=p+24,*target=p+40;
    if(!nonce_valid(s,remote))return SL_STALE;
    if(kind==HELLO) {
        if(memcmp(target,zero_nonce,SL_AUTH_NONCE))return SL_BAD;
    } else if(memcmp(target,s->nonce,SL_AUTH_NONCE))return SL_STALE;
    if(s->established && memcmp(remote,s->peer,SL_AUTH_NONCE))return SL_STALE;
    uint8_t tag[SL_AUTH_TAG];
    size_t plain=n-SL_AUTH_TAG;
    if(!s->crypto.hmac(s->key,p,plain,tag))return fail(s);
    bool valid=s->crypto.equal(tag,p+plain,SL_AUTH_TAG);
    sl_secure_clear(tag,sizeof tag);
    if(!valid)return SL_BAD;
    if(kind==HELLO) {
        if(!s->established)memcpy(s->candidate,remote,SL_AUTH_NONCE);
        s->proof_pending=true;return SL_WAIT;
    }
    if(kind==PROOF) {
        if(s->established)return SL_STALE;
        /* Only a valid proof naming our fresh challenge can select the peer.
           A replayed HELLO alone never establishes or resets a session. */
        memcpy(s->peer,remote,SL_AUTH_NONCE);s->established=true;s->last_data=now;
        s->proof_pending=true;return SL_WAIT;
    }
    if(!s->established)return SL_STALE;
    sl_input_packet parsed;
    if(sl_decode_inputs(s->session,1-s->player,p+SL_AUTH_HEADER,p[6],&parsed)!=SL_OK)return SL_BAD;
    if(!replay_accept(s,seq))return SL_STALE;
    memcpy(out,p+SL_AUTH_HEADER,p[6]);*len=p[6];s->last_data=now;return SL_OK;
}
bool sl_auth_expired(sl_auth *s,uint64_t now,uint32_t handshake,uint32_t data) {
    if(!observe(s,now))return true;
    if(!handshake||!data){(void)fail(s);return true;}
    if((!s->established && now-s->started>=handshake) ||
       (s->established && now-s->last_data>=data)) {
        (void)fail(s);return true;
    }
    return false;
}
