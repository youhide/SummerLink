#include "remote.h"
#include "crypto_openssl.h"
#include "crypto_gcm_openssl.h"
#ifdef SL_TEST_MBEDTLS
#include "crypto_mbedtls.h"
#include "crypto_gcm_mbedtls.h"
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void start(sl_remote r[2],unsigned epoch,bool mixed){
    uint8_t key[32],nonce[16];for(unsigned i=0;i<32;i++)key[i]=(uint8_t)(i+1);
    for(unsigned role=0;role<2;role++){
        const sl_crypto *crypto=&sl_test_openssl;const sl_gcm *gcm=&sl_openssl_gcm;
#ifdef SL_TEST_MBEDTLS
        if(role){crypto=&sl_mbedtls_crypto;gcm=&sl_mbedtls_gcm;}
#endif
        memset(nonce,(int)(1+role+epoch*2),sizeof nonce);
        sl_result result=mixed&&role?sl_remote_init(&r[role],crypto,gcm,42,role,key,nonce,0):
            sl_remote_init_stadium(&r[role],crypto,gcm,42,role,key,nonce,0);
        assert(result==SL_OK);
    }
    for(uint64_t now=0;now<1000;now+=10)for(unsigned role=0;role<2;role++){
        uint8_t wire[SL_REMOTE_MAX],out[SL_STADIUM_WIRE_MAX];size_t n,len;sl_remote_kind kind;
        sl_result result=sl_remote_control(&r[role],now,wire,&n);
        if(result==SL_OK){
            if(mixed&&!role)result=sl_remote_receive(&r[1],now,wire,n,out,&len);
            else result=sl_remote_stadium_receive(&r[1-role],now,wire,n,out,&len,&kind);
            assert(result==SL_WAIT||result==SL_STALE||result==SL_BAD);
        }else assert(result==SL_WAIT);
    }
    assert(r[0].ready==!mixed&&r[1].ready==!mixed);
}
static size_t heartbeat(sl_remote *remote,uint64_t now,uint8_t *p){
    sl_stadium_bridge b;size_t n;
    assert(sl_stadium_bridge_init(&b,42,remote->auth.player,now)==SL_OK);
    assert(sl_stadium_bridge_tick(&b,&remote->auth,now,p,&n)==SL_OK&&n==92);
    return n;
}
int main(void){
    sl_remote r[2];start(r,0,true);
    sl_remote_clear(&r[0]);sl_remote_clear(&r[1]);start(r,0,false);
    uint8_t raw[SL_UDP_MAX],wire[SL_REMOTE_MAX],sealed[SL_REMOTE_MAX],out[SL_STADIUM_WIRE_MAX],inner[SL_STADIUM_WIRE_MAX];size_t n,len;
    sl_remote_kind kind;sl_input sample={7,1,2};size_t m=sl_encode(raw,42,0,0,&sample,1);
    assert(sl_remote_input(&r[0],1000,raw,m,wire,&n)==SL_OK&&sl_action_get(wire+16,8)==1);
    assert(sl_remote_stadium_receive(&r[1],1000,wire,n,out,&len,&kind)==SL_OK&&kind==SL_REMOTE_INPUT&&len==m&&!memcmp(out,raw,m));
    assert(sl_remote_stadium_receive(&r[1],1000,wire,n,out,&len,&kind)==SL_STALE);
    size_t body=heartbeat(&r[0],1001,inner);
    assert(sl_remote_stadium_receive(&r[1],1001,inner,body,out,&len,&kind)==SL_BAD); /* no clear semantic */
    assert(sl_remote_stadium_semantic(&r[0],1001,inner,body,sealed,&n)==SL_OK&&n==SL_REMOTE_MAX&&sl_action_get(sealed+16,8)==2);
    uint64_t high=r[1].auth.rx_high,seen=r[1].auth.rx_seen;
    sealed[n-1]^=1;assert(sl_remote_stadium_receive(&r[1],1001,sealed,n,out,&len,&kind)==SL_BAD);
    assert(r[1].auth.rx_high==high&&r[1].auth.rx_seen==seen);sealed[n-1]^=1;
    assert(sl_remote_stadium_receive(&r[1],1001,sealed,n,out,&len,&kind)==SL_OK&&kind==SL_REMOTE_SEMANTIC&&len==body&&!memcmp(out,inner,body));
    assert(sl_remote_stadium_receive(&r[1],1001,sealed,n,out,&len,&kind)==SL_STALE);
    body=heartbeat(&r[0],1002,inner);
    assert(sl_remote_stadium_semantic(&r[0],1002,inner,body,wire,&n)==SL_OK&&sl_action_get(wire+16,8)==3);
    /* A valid GCM record with invalid canonical zero padding is rejected
       before replay mutation; the genuine record at that sequence survives. */
    uint8_t payload[SL_AUTH_MAX]={0},invalid[SL_REMOTE_MAX],iv[SL_REMOTE_IV]={0};
    memcpy(payload,"SLX1",4);payload[4]=(uint8_t)body;memcpy(payload+8,inner,body);payload[sizeof payload-1]=1;
    memcpy(invalid,wire,SL_REMOTE_HEADER);sl_action_put(iv+4,3,8);
    assert(r[0].gcm.seal(r[0].tx_key,iv,invalid,SL_REMOTE_HEADER,payload,sizeof payload,invalid+SL_REMOTE_HEADER,invalid+SL_REMOTE_HEADER+sizeof payload));
    high=r[1].auth.rx_high;seen=r[1].auth.rx_seen;
    assert(sl_remote_stadium_receive(&r[1],1002,invalid,n,out,&len,&kind)==SL_BAD&&r[1].auth.rx_high==high&&r[1].auth.rx_seen==seen);
    assert(sl_remote_stadium_receive(&r[1],1002,wire,n,out,&len,&kind)==SL_OK);
    assert(sl_remote_input(&r[0],1003,raw,m,wire,&n)==SL_OK&&sl_action_get(wire+16,8)==4);
    assert(sl_remote_stadium_receive(&r[1],1003,wire,n,out,&len,&kind)==SL_OK&&kind==SL_REMOTE_INPUT);
    assert(sl_remote_receive(&r[1],1003,wire,n,out,&len)==SL_BAD); /* ordinary API cannot downgrade */
    sl_remote_clear(&r[0]);sl_remote_clear(&r[1]);start(r,1,false);
    assert(sl_remote_stadium_receive(&r[1],1000,sealed,SL_REMOTE_MAX,out,&len,&kind)==SL_BAD);
    body=heartbeat(&r[0],1000,inner);r[0].auth.tx_seq=SL_REMOTE_RECORD_LIMIT;
    assert(sl_remote_stadium_semantic(&r[0],1000,inner,body,wire,&n)==SL_BAD&&r[0].failed);
    sl_remote_clear(&r[1]);
    puts("Stadium SLE1: separate handshake/key domain, shared menu/semantic nonce counter, canonical padding, tamper/replay/fresh transcript and exhaustion passed");
}
