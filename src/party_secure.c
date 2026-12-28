#include "party_secure.h"
#include "provision.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#define LIMIT (UINT64_C(1)<<48)
static const uint8_t zero[16]={0};
static const char digits[]="0123456789abcdef";
static void hex(char *out,const uint8_t *p,size_t n){
    for(size_t i=0;i<n;i++){out[i*2]=digits[p[i]>>4];out[i*2+1]=digits[p[i]&15];}
    out[2*n]=0;
}
static int nibble(uint8_t c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:-1;}
static bool unhex(const uint8_t *p,uint8_t *out,size_t n){
    for(size_t i=0;i<n;i++){
        int hi=nibble(p[2*i]),lo=nibble(p[2*i+1]);if(hi<0||lo<0)return false;
        out[i]=(uint8_t)((hi<<4)|lo);
    }return true;
}
static void put64(uint8_t *p,uint64_t v){for(unsigned i=0;i<8;i++)p[i]=(uint8_t)(v>>(56-8*i));}
static uint64_t get64(const uint8_t *p){uint64_t v=0;for(unsigned i=0;i<8;i++)v=v<<8|p[i];return v;}
static void iv(uint8_t out[12],uint64_t seq){memset(out,0,12);put64(out+4,seq);}
static bool varied(const uint8_t *key){uint8_t v=0;for(unsigned i=1;i<32;i++)v|=key[i]^key[0];return v!=0;}
void sl_party_secure_clear(sl_party_secure *s){sl_secure_clear(s,sizeof *s);s->failed=true;}
sl_result sl_party_secure_init(sl_party_secure *s,const sl_crypto *crypto,const sl_gcm *gcm,
    uint64_t session,unsigned role,const uint8_t key[32],const uint8_t nonce[16]){
    if(!s)return SL_BAD;
    sl_party_secure_clear(s);
    if(!crypto||!crypto->hmac||!crypto->equal||!gcm||!gcm->seal||!gcm->open||!session||role>=4||!key||!nonce||
        !varied(key)||!memcmp(nonce,zero,sizeof zero))return SL_BAD;
    s->crypto=*crypto;s->gcm=*gcm;s->session=session;s->role=role;
    memcpy(s->key,key,32);memcpy(s->client,nonce,16);s->failed=false;return SL_OK;
}
static bool derive(sl_party_secure *s){
    static const char domain[]="SummerLink SLP2 directional AES-256-GCM key v1";
    uint8_t data[sizeof domain-1+8+1+16+16+3];
    size_t off=sizeof domain-1;memcpy(data,domain,off);
    put64(data+off,s->session);off+=8;data[off++]=(uint8_t)s->role;
    memcpy(data+off,s->client,16);off+=16;memcpy(data+off,s->server,16);off+=16;
    memcpy(data+off,"C2H",3);bool ok=s->crypto.hmac(s->key,data,sizeof data,s->tx_key);
    memcpy(data+off,"H2C",3);ok=ok&&s->crypto.hmac(s->key,data,sizeof data,s->rx_key);
    sl_secure_clear(data,sizeof data);
    if(!ok)sl_party_secure_clear(s);
    return ok;
}
sl_result sl_party_secure_control(sl_party_secure *s,uint8_t out[SL_PARTY_SECURE_MAX],size_t *len){
    *len=0;if(s->failed)return SL_BAD;if(s->ready)return SL_WAIT;
    char client[33],server[33];hex(client,s->client,16);hex(server,s->server,16);
    int n=s->challenge?
        snprintf((char*)out,SL_PARTY_SECURE_MAX,"SLP2 %u %016" PRIx64 " proof %s %s",s->role,s->session,client,server):
        snprintf((char*)out,SL_PARTY_SECURE_MAX,"SLP2 %u %016" PRIx64 " hello %s",s->role,s->session,client);
    if(n<0||(size_t)n+65>SL_PARTY_TEXT_MAX)return SL_BAD;
    uint8_t tag[32];
    if(!s->crypto.hmac(s->key,out,(size_t)n,tag)){sl_party_secure_clear(s);return SL_BAD;}
    out[n]=' ';hex((char*)out+n+1,tag,sizeof tag);sl_secure_clear(tag,sizeof tag);*len=(size_t)n+65;
    return SL_OK;
}
static sl_result handshake(sl_party_secure *s,const uint8_t *p,size_t n){
    if(n<65||n>SL_PARTY_TEXT_MAX||p[n-65]!=' ')return SL_BAD;
    const size_t body=n-65;uint8_t expected[32],tag[32];
    if(!unhex(p+body+1,tag,32)||!s->crypto.hmac(s->key,p,body,expected))return SL_BAD;
    bool authentic=s->crypto.equal(tag,expected,32);sl_secure_clear(tag,sizeof tag);sl_secure_clear(expected,sizeof expected);
    if(!authentic)return SL_BAD;
    char client[33],prefix[128];hex(client,s->client,16);
    for(unsigned k=0;k<2;k++){
        const char *kind=k?"ready":"challenge";
        int count=snprintf(prefix,sizeof prefix,"SLP2 %u %016" PRIx64 " %s %s ",s->role,s->session,kind,client);
        if(count<0||(size_t)count+32!=body||memcmp(prefix,p,(size_t)count))continue;
        uint8_t server[16];
        if(!unhex(p+count,server,16)||!memcmp(server,zero,16)||!memcmp(server,s->client,16)||
           (s->challenge&&memcmp(server,s->server,16)))return SL_BAD;
        if(!k){memcpy(s->server,server,16);s->challenge=true;return SL_WAIT;}
        if(!s->challenge)return SL_BAD;
        if(!s->ready){if(!derive(s))return SL_BAD;s->ready=true;}
        return SL_WAIT;
    }
    return SL_BAD;
}
sl_result sl_party_secure_seal(sl_party_secure *s,const uint8_t *p,size_t n,
    uint8_t out[SL_PARTY_SECURE_MAX],size_t *len){
    *len=0;if(s->failed||!p||!n||n>SL_PARTY_TEXT_MAX)return SL_BAD;
    if(!s->ready)return SL_WAIT;
    if(s->tx>=LIMIT-1){sl_party_secure_clear(s);return SL_BAD;}
    const uint64_t seq=++s->tx;
    memcpy(out,"SLP2",4);out[4]=(uint8_t)s->role;out[5]=out[6]=out[7]=0;
    put64(out+8,s->session);put64(out+16,seq);out[24]=(uint8_t)(n>>8);out[25]=(uint8_t)n;
    uint8_t nonce[12];iv(nonce,seq);
    if(!s->gcm.seal(s->tx_key,nonce,out,SL_PARTY_SECURE_HEADER,p,n,
        out+SL_PARTY_SECURE_HEADER,out+SL_PARTY_SECURE_HEADER+n)){
        sl_party_secure_clear(s);return SL_BAD;
    }
    *len=SL_PARTY_SECURE_HEADER+n+16;return SL_OK;
}
sl_result sl_party_secure_receive(sl_party_secure *s,const uint8_t *p,size_t n,
    uint8_t out[SL_PARTY_TEXT_MAX],size_t *len){
    *len=0;if(s->failed||!p||n<5||n>SL_PARTY_SECURE_MAX)return SL_BAD;
    if(!memcmp(p,"SLP2 ",5))return handshake(s,p,n);
    if(!s->ready||n<SL_PARTY_SECURE_HEADER+17||memcmp(p,"SLP2",4)||p[4]!=s->role||p[5]!=1||p[6]||p[7]||get64(p+8)!=s->session)return SL_BAD;
    const uint64_t seq=get64(p+16);const size_t payload=(size_t)p[24]<<8|p[25];
    if(!seq||seq>=LIMIT||!payload||payload>SL_PARTY_TEXT_MAX||n!=SL_PARTY_SECURE_HEADER+payload+16)return SL_BAD;
    if(seq<=s->rx_high){
        const uint64_t age=s->rx_high-seq;if(age>=64||(s->rx_seen&(UINT64_C(1)<<age)))return SL_STALE;
    }
    uint8_t nonce[12];iv(nonce,seq);
    if(!s->gcm.open(s->rx_key,nonce,p,SL_PARTY_SECURE_HEADER,p+SL_PARTY_SECURE_HEADER,payload,
        p+SL_PARTY_SECURE_HEADER+payload,out)){sl_secure_clear(out,SL_PARTY_TEXT_MAX);return SL_BAD;}
    if(seq>s->rx_high){
        const uint64_t distance=seq-s->rx_high;s->rx_seen=distance>=64?1:(s->rx_seen<<distance)|1;s->rx_high=seq;
    }else s->rx_seen|=UINT64_C(1)<<(s->rx_high-seq);
    *len=payload;return SL_OK;
}
