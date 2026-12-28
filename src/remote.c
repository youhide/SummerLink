#include "remote.h"
#include "provision.h"
#include <string.h>

static const uint8_t handshake_domain[]="SummerLink SLE1 handshake key";
static const uint8_t traffic_domain[]="SummerLink SLE1 AES-256-GCM";
enum { INNER_HELLO=1,INNER_PROOF=2,INNER_INPUT=3 };
static void put64(uint8_t *p,uint64_t x){
    for(unsigned i=0;i<8;i++)p[i]=(uint8_t)(x>>(56-8*i));
}
static uint64_t get64(const uint8_t *p){
    uint64_t x=0;for(unsigned i=0;i<8;i++)x=(x<<8)|p[i];return x;
}
static sl_result fail(sl_remote *s){sl_remote_clear(s);return SL_BAD;}
void sl_remote_clear(sl_remote *s){sl_secure_clear(s,sizeof *s);s->failed=true;}
static bool varied(const uint8_t *key){
    uint8_t diff=0;for(unsigned i=1;i<SL_AUTH_KEY;i++)diff|=key[i]^key[0];return diff!=0;
}
sl_result sl_remote_init(sl_remote *s,const sl_crypto *crypto,const sl_gcm *gcm,uint64_t session,
    unsigned role,const uint8_t key[SL_AUTH_KEY],const uint8_t nonce[SL_AUTH_NONCE],uint64_t now){
    sl_secure_clear(s,sizeof *s);
    if(!crypto||!crypto->hmac||!crypto->equal||!gcm||!gcm->seal||!gcm->open||!key||!nonce||
       !session||role>1||!varied(key))return fail(s);
    uint8_t derived[SL_AUTH_KEY];
    bool ok=crypto->hmac(key,handshake_domain,sizeof handshake_domain-1,derived)&&
        sl_auth_init(&s->auth,crypto,session,role,derived,nonce,now)==SL_OK;
    sl_secure_clear(derived,sizeof derived);
    if(!ok)return fail(s);
    s->gcm=*gcm;memcpy(s->master,key,SL_AUTH_KEY);return SL_OK;
}
/* HKDF-SHA256 extract with salt nonce(role0)||nonce(role1), then single-block
 * expand for each role with domain, session, sender role and block index 1.
 * Both input challenges are authenticated by the domain-separated handshake. */
static bool derive(sl_remote *s){
    if(s->ready)return true;
    if(!s->auth.established)return false;
    uint8_t salt[32],prk[32],info[sizeof traffic_domain-1+8+2],keys[2][SL_AUTH_KEY];
    memcpy(salt,s->auth.player?s->auth.peer:s->auth.nonce,SL_AUTH_NONCE);
    memcpy(salt+SL_AUTH_NONCE,s->auth.player?s->auth.nonce:s->auth.peer,SL_AUTH_NONCE);
    memcpy(info,traffic_domain,sizeof traffic_domain-1);put64(info+sizeof traffic_domain-1,s->auth.session);
    info[sizeof info-1]=1;
    bool ok=s->auth.crypto.hmac(salt,s->master,sizeof s->master,prk);
    for(unsigned role=0;ok&&role<2;role++){
        info[sizeof info-2]=(uint8_t)role;
        ok=s->auth.crypto.hmac(prk,info,sizeof info,keys[role]);
    }
    if(ok){
        memcpy(s->tx_key,keys[s->auth.player],SL_AUTH_KEY);
        memcpy(s->rx_key,keys[1-s->auth.player],SL_AUTH_KEY);
        s->ready=true;
    }
    sl_secure_clear(salt,sizeof salt);sl_secure_clear(prk,sizeof prk);sl_secure_clear(info,sizeof info);
    sl_secure_clear(keys,sizeof keys);sl_secure_clear(s->master,sizeof s->master);
    return ok;
}
static void iv_for(uint64_t seq,uint8_t iv[SL_REMOTE_IV]){
    memset(iv,0,SL_REMOTE_IV);put64(iv+4,seq);
}
sl_result sl_remote_control(sl_remote *s,uint64_t now,uint8_t out[SL_REMOTE_MAX],size_t *len){
    *len=0;if(s->failed)return SL_BAD;
    sl_result r=sl_auth_control(&s->auth,now,out,len);
    if(s->auth.failed)return fail(s);
    return r;
}
sl_result sl_remote_input(sl_remote *s,uint64_t now,const uint8_t *p,size_t n,uint8_t out[SL_REMOTE_MAX],size_t *len){
    *len=0;if(s->failed)return SL_BAD;
    if(!s->ready)return SL_WAIT;
    if(s->auth.tx_seq>=SL_REMOTE_RECORD_LIMIT)return fail(s);
    uint8_t inner[SL_AUTH_MAX],iv[SL_REMOTE_IV];size_t inner_len=0;
    sl_result r=sl_auth_input(&s->auth,now,p,n,inner,&inner_len);
    if(r!=SL_OK){sl_secure_clear(inner,sizeof inner);return s->auth.failed?fail(s):r;}
    uint64_t seq=s->auth.tx_seq;
    memcpy(out,SL_REMOTE_MAGIC,4);out[4]=(uint8_t)s->auth.player;out[5]=0;
    out[6]=(uint8_t)(inner_len>>8);out[7]=(uint8_t)inner_len;
    put64(out+8,s->auth.session);put64(out+16,seq);iv_for(seq,iv);
    bool ok=s->gcm.seal(s->tx_key,iv,out,SL_REMOTE_HEADER,inner,inner_len,
        out+SL_REMOTE_HEADER,out+SL_REMOTE_HEADER+inner_len);
    sl_secure_clear(inner,sizeof inner);sl_secure_clear(iv,sizeof iv);
    if(!ok){sl_secure_clear(out,SL_REMOTE_MAX);return fail(s);}
    *len=SL_REMOTE_HEADER+inner_len+SL_REMOTE_TAG;return SL_OK;
}
sl_result sl_remote_receive(sl_remote *s,uint64_t now,const uint8_t *p,size_t n,uint8_t out[SL_UDP_MAX],size_t *len){
    *len=0;if(s->failed||!p||n<4)return SL_BAD;
    if(!memcmp(p,SL_AUTH_MAGIC,4)){
        /* Only domain-separated handshake control may be plaintext. A valid
         * ordinary SLN3 input is still refused; there is no downgrade. */
        if(n!=SL_AUTH_HEADER+SL_AUTH_TAG||(p[4]!=INNER_HELLO&&p[4]!=INNER_PROOF))return SL_BAD;
        sl_result r=sl_auth_receive(&s->auth,now,p,n,out,len);
        if(s->auth.failed)return fail(s);
        if(s->auth.established&&!derive(s))return fail(s);
        return r;
    }
    if(!s->ready||n<SL_REMOTE_HEADER+SL_REMOTE_TAG||n>SL_REMOTE_MAX||memcmp(p,SL_REMOTE_MAGIC,4)||
       p[5]||p[4]!=1-s->auth.player||get64(p+8)!=s->auth.session)return SL_BAD;
    size_t inner_len=((size_t)p[6]<<8)|p[7];uint64_t seq=get64(p+16);
    if(inner_len<=SL_AUTH_HEADER+SL_AUTH_TAG||inner_len>SL_AUTH_MAX||
       n!=SL_REMOTE_HEADER+inner_len+SL_REMOTE_TAG||!seq||seq>SL_REMOTE_RECORD_LIMIT)return SL_BAD;
    /* Reject already-seen/too-old counters before doing GCM work. No receive
     * state changes until the authenticated inner record is accepted. */
    if(seq<=s->auth.rx_high){
        uint64_t age=s->auth.rx_high-seq;
        if(age>=SL_AUTH_REPLAY||(s->auth.rx_seen&(UINT64_C(1)<<age)))return SL_STALE;
    }
    uint8_t inner[SL_AUTH_MAX],iv[SL_REMOTE_IV];iv_for(seq,iv);
    bool ok=s->gcm.open(s->rx_key,iv,p,SL_REMOTE_HEADER,p+SL_REMOTE_HEADER,inner_len,
        p+SL_REMOTE_HEADER+inner_len,inner);
    sl_secure_clear(iv,sizeof iv);
    sl_result r=SL_BAD;
    if(ok&&!memcmp(inner,SL_AUTH_MAGIC,4)&&inner[4]==INNER_INPUT&&get64(inner+16)==seq)
        r=sl_auth_receive(&s->auth,now,inner,inner_len,out,len);
    sl_secure_clear(inner,sizeof inner);
    return s->auth.failed?fail(s):r;
}
bool sl_remote_expired(sl_remote *s,uint64_t now,uint32_t handshake,uint32_t data){
    if(s->failed||sl_auth_expired(&s->auth,now,handshake,data)){(void)fail(s);return true;}
    return false;
}
