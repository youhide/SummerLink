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
static void encrypted(void){
    sl_relay s;uint8_t wire[SL_RELAY_MAX],inner[SL_REMOTE_MAX],payload[SL_REMOTE_MAX]={0};
    uint8_t legacy[SL_AUTH_MAX+1];size_t n,len;char text[SL_RELAY_MAX],encoded[SL_REMOTE_MAX*2+1];
    memset(legacy,0x5a,sizeof legacy);
    assert(sl_relay_init_encrypted(&s,&test_crypto,"encrypted-room01",42,0,key,nonce,0)==SL_OK);
    assert(sl_relay_tick(&s,0,wire,&n)==SL_OK&&!memcmp(wire,"SLR2 hello ",11));
    snprintf(text,sizeof text,"SLR1 challenge encrypted-room01 0 %s %s",nonce_hex,challenge);sign(wire,&n,text);
    assert(sl_relay_receive_encrypted(&s,0,wire,n,inner,&len)==SL_STALE&&s.phase==SL_RELAY_HELLO);
    snprintf(text,sizeof text,"SLR2 challenge encrypted-room01 0 %s %s",nonce_hex,challenge);sign(wire,&n,text);
    assert(sl_relay_receive(&s,0,wire,n,legacy,&len)==SL_BAD&&!len&&legacy[SL_AUTH_MAX]==0x5a);
    assert(sl_relay_receive_encrypted(&s,0,wire,n,inner,&len)==SL_WAIT&&s.phase==SL_RELAY_PROOF);
    assert(sl_relay_tick(&s,0,wire,&n)==SL_OK&&!memcmp(wire,"SLR2 proof ",11));
    snprintf(text,sizeof text,"SLR2 ack encrypted-room01 0 %s",challenge);sign(wire,&n,text);
    assert(sl_relay_receive_encrypted(&s,0,wire,n,inner,&len)==SL_WAIT&&s.phase==SL_RELAY_PEER);
    assert(sl_relay_tick(&s,0,wire,&n)==SL_OK&&s.query==1);
    snprintf(text,sizeof text,"SLR2 peer-at encrypted-room01 0 %s 0000000000000001 8.8.8.8:42464",challenge);sign(wire,&n,text);
    assert(sl_relay_receive_encrypted(&s,0,wire,n,inner,&len)==SL_STALE&&s.phase==SL_RELAY_PEER);
    snprintf(text,sizeof text,"SLR2 peer-at encrypted-room01 0 %s 0000000000000001 127.0.0.1:42464",challenge);sign(wire,&n,text);
    assert(sl_relay_receive_encrypted(&s,0,wire,n,inner,&len)==SL_WAIT&&s.phase==SL_RELAY_READY);
    uint8_t plain[114]={0};memcpy(plain,"SLN3",4);plain[4]=3;plain[6]=26;plain[15]=42;plain[23]=1;
    assert(sl_relay_send_encrypted(&s,0,plain,sizeof plain,wire,&n)==SL_BAD&&!n);
    memcpy(payload,"SLE1",4);payload[7]=142;payload[15]=42;payload[23]=1;
    assert(sl_relay_send(&s,0,payload,sizeof payload,wire,&n)==SL_BAD&&!n);
    assert(sl_relay_send_encrypted(&s,0,payload,sizeof payload,wire,&n)==SL_OK&&n<=SL_RELAY_MAX);
    payload[4]=1;
    for(unsigned i=0;i<SL_REMOTE_MAX;i++)sprintf(encoded+2*i,"%02x",payload[i]);
    snprintf(text,sizeof text,"SLR2 from encrypted-room01 1 %s 0000000000000002 %s",challenge,encoded);sign(wire,&n,text);
    wire[n-1]^=1;assert(sl_relay_receive_encrypted(&s,0,wire,n,inner,&len)==SL_BAD&&!len&&!s.rx_high);
    wire[n-1]^=1;
    assert(sl_relay_receive(&s,0,wire,n,legacy,&len)==SL_BAD&&!len&&legacy[SL_AUTH_MAX]==0x5a);
    assert(sl_relay_receive_encrypted(&s,0,wire,n,inner,&len)==SL_OK&&len==SL_REMOTE_MAX&&!memcmp(payload,inner,len));
    assert(sl_relay_receive_encrypted(&s,0,wire,n,inner,&len)==SL_STALE&&!len);
    assert(sl_relay_receive_encrypted(&s,120000,wire,n,inner,&len)==SL_BAD&&s.phase==SL_RELAY_FAILED);
    for(unsigned i=0;i<32;i++)assert(!s.key[i]);
    assert(sl_relay_init_encrypted_private(&s,&test_crypto,"encrypted-room01",42,0,key,nonce,0,
        0xc0a8050au,0xfffe0000u,0xc0a80501u)==SL_BAD);
    assert(sl_relay_init_encrypted_private(&s,&test_crypto,"encrypted-room01",42,0,key,nonce,0,
        0xc0a8050au,0xffffff00u,0xc0a80501u)==SL_OK);
    assert(sl_relay_tick(&s,0,wire,&n)==SL_OK);
    snprintf(text,sizeof text,"SLR2 challenge encrypted-room01 0 %s %s",nonce_hex,challenge);sign(wire,&n,text);
    assert(sl_relay_receive_encrypted(&s,0,wire,n,inner,&len)==SL_WAIT);
    assert(sl_relay_tick(&s,0,wire,&n)==SL_OK);
    snprintf(text,sizeof text,"SLR2 ack encrypted-room01 0 %s",challenge);sign(wire,&n,text);
    assert(sl_relay_receive_encrypted(&s,0,wire,n,inner,&len)==SL_WAIT);
    assert(sl_relay_tick(&s,0,wire,&n)==SL_OK);
    const char *bad_peers[]={"8.8.8.8:42464","127.0.0.1:42464","192.168.6.11:42464","192.168.5.1:42464","192.168.5.10:42464","192.168.5.255:42464","192.168.5.11:80"};
    for(unsigned i=0;i<sizeof bad_peers/sizeof bad_peers[0];i++){
        snprintf(text,sizeof text,"SLR2 peer-at encrypted-room01 0 %s 0000000000000001 %s",challenge,bad_peers[i]);sign(wire,&n,text);
        assert(sl_relay_receive_encrypted(&s,0,wire,n,inner,&len)==SL_STALE&&s.phase==SL_RELAY_PEER);
    }
    snprintf(text,sizeof text,"SLR2 peer-at encrypted-room01 0 %s 0000000000000001 192.168.5.11:42464",challenge);sign(wire,&n,text);
    assert(sl_relay_receive_encrypted(&s,0,wire,n,inner,&len)==SL_WAIT&&s.phase==SL_RELAY_READY);
    sl_relay_clear(&s);
    puts("SLR2 explicit mode, maximum ciphertext bounds, legacy buffer guard, public peer hint, tamper/replay and key clearing: PASS");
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
    encrypted();
    /* The explicit Stadium client has a bounded 30-minute absolute upper
       lease; ordinary SLR2's two-minute cap stays unchanged. */
    assert(sl_relay_init_stadium_encrypted(&s,&test_crypto,"room-a",42,0,key,nonce,0)==SL_OK);
    s.phase=SL_RELAY_READY; /* isolate only the local lease gate; admission above is independently tested */
    assert(sl_relay_tick(&s,SL_RELAY_LIFETIME_MS,wire,&n)==SL_WAIT&&!n);
    assert(sl_relay_tick(&s,SL_RELAY_STADIUM_LIFETIME_MS-1,wire,&n)==SL_WAIT&&!n);
    assert(sl_relay_tick(&s,SL_RELAY_STADIUM_LIFETIME_MS,wire,&n)==SL_BAD&&s.phase==SL_RELAY_FAILED);
    assert(sl_relay_init_stadium_encrypted_private(&s,&test_crypto,"room-a",42,0,key,nonce,0,
        0xc0a80510,0xffffff00,0xc0a80511)==SL_OK&&s.stadium);
    assert(sl_relay_init_stadium_encrypted_private(&s,&test_crypto,"room-a",42,0,key,nonce,0,
        0xc0a80510,0xffffff00,0x08080808)==SL_BAD);
    puts("Explicit Stadium relay lease and private endpoint policy: PASS");
}
