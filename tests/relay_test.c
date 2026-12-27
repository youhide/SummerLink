#include "relay.h"
#ifdef SL_RELAY_MBEDTLS
#include "crypto_mbedtls.h"
#define test_crypto sl_mbedtls_crypto
#else
#include "crypto_openssl.h"
#define test_crypto sl_test_openssl
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint8_t key[32],nonce[16];
static const char nonce_hex[]="01010101010101010101010101010101";
static const char challenge[]="02020202020202020202020202020202";
static void sign(uint8_t out[SL_RELAY_MAX],size_t *n,const char *body){
    uint8_t tag[32];size_t len=strlen(body);assert(len+65<SL_RELAY_MAX);
    assert(test_crypto.hmac(key,(const uint8_t*)body,len,tag));
    memcpy(out,body,len);out[len]=' ';for(unsigned i=0;i<32;i++)sprintf((char*)out+len+1+i*2,"%02x",tag[i]);*n=len+65;
}
static void body(char *out,size_t cap,const char *kind,const char *extra){
    int n=snprintf(out,cap,"SLR1 %s room-a 0 %s%s",kind,challenge,extra);
    assert(n>0&&(size_t)n<cap);
}
int main(void){
    for(unsigned i=0;i<32;i++)key[i]=(uint8_t)(i+1);
    memset(nonce,1,sizeof nonce);
    sl_relay s;uint8_t wire[SL_RELAY_MAX],inner[SL_AUTH_MAX];size_t n,len;char text[400];
    uint8_t weak[32];memset(weak,7,sizeof weak);
    assert(sl_relay_init(&s,&test_crypto,"room-a",42,0,weak,nonce,0)==SL_BAD&&s.phase==SL_RELAY_FAILED);
    assert(sl_relay_init(&s,&test_crypto,"room-a",42,0,key,nonce,0)==SL_OK);
    assert(sl_relay_tick(&s,0,wire,&n)==SL_OK&&n>65);
    assert(sl_relay_tick(&s,249,wire,&n)==SL_WAIT&&!n);
    assert(sl_relay_tick(&s,250,wire,&n)==SL_OK);
    snprintf(text,sizeof text,"SLR1 challenge room-a 0 %s %s",nonce_hex,challenge);sign(wire,&n,text);
    wire[n-1]^=1;assert(sl_relay_receive(&s,250,wire,n,inner,&len)==SL_BAD&&!len);
    wire[n-1]^=1;assert(sl_relay_receive(&s,250,wire,n,inner,&len)==SL_WAIT&&s.phase==SL_RELAY_PROOF);
    assert(sl_relay_tick(&s,250,wire,&n)==SL_OK);
    body(text,sizeof text,"ack","");sign(wire,&n,text);
    assert(sl_relay_receive(&s,250,wire,n,inner,&len)==SL_WAIT&&s.phase==SL_RELAY_PEER);
    assert(sl_relay_tick(&s,250,wire,&n)==SL_OK&&s.query==1);
    body(text,sizeof text,"peer-at"," 0000000000000002 127.0.0.1:3456");sign(wire,&n,text);
    assert(sl_relay_receive(&s,250,wire,n,inner,&len)==SL_STALE&&s.phase==SL_RELAY_PEER);
    body(text,sizeof text,"peer-at"," 0000000000000001 127.0.0.1:3456");sign(wire,&n,text);
    assert(sl_relay_receive(&s,250,wire,n,inner,&len)==SL_WAIT&&s.phase==SL_RELAY_READY);
    uint8_t payload[88]={0};memcpy(payload,"SLN3",4);payload[4]=1;payload[15]=42;
    assert(sl_relay_send(&s,250,payload,sizeof payload,wire,&n)==SL_OK);
    payload[5]=1;
    char hex[177];for(unsigned i=0;i<88;i++)sprintf(hex+2*i,"%02x",payload[i]);
    snprintf(text,sizeof text,"SLR1 from room-a 1 %s 0000000000000003 %s",challenge,hex);sign(wire,&n,text);
    assert(sl_relay_receive(&s,251,wire,n,inner,&len)==SL_OK&&len==88&&!memcmp(inner,payload,88));
    assert(sl_relay_receive(&s,251,wire,n,inner,&len)==SL_STALE&&!len);
    snprintf(text,sizeof text,"SLR1 from room-a 1 %s 0000000000000002 %s",challenge,hex);sign(wire,&n,text);
    assert(sl_relay_receive(&s,251,wire,n,inner,&len)==SL_OK&&len==88);
    /* Authenticated but malformed outer messages must never escape into the
       inner game path. Vary token count, ASCII fields and frame lengths. */
    uint32_t rng=0x7ab20113u;
    for(unsigned round=0;round<1024;round++){
        size_t count=1+round%200;
        for(size_t i=0;i<count;i++){rng=rng*1664525u+1013904223u;text[i]=(char)(32+(rng>>24)%95);}
        text[count]=0;sign(wire,&n,text);
        assert(sl_relay_receive(&s,252,wire,n,inner,&len)!=SL_OK&&!len&&s.phase==SL_RELAY_READY);
    }
    assert(sl_relay_receive(&s,120000,wire,n,inner,&len)==SL_BAD&&s.phase==SL_RELAY_FAILED);
    for(unsigned i=0;i<32;i++)assert(!s.key[i]);
    assert(sl_relay_init(&s,&test_crypto,"room-a",42,0,key,nonce,0)==SL_OK);
    assert(sl_relay_tick(&s,15000,wire,&n)==SL_BAD&&s.phase==SL_RELAY_FAILED);
    puts("SLR1 admission, exact opaque delivery, replay, stale ACK, forged tag, timeout, 1024 malformed signed messages and key clearing: PASS");
}
