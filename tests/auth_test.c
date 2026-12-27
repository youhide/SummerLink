#include "auth.h"
#include "lan.h"
#include "provision.h"
#include "crypto_openssl.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#ifdef SL_TEST_MBEDTLS
#include "crypto_mbedtls.h"
#endif
static const uint64_t sid=0x1122334455667788ULL;
static uint8_t key[SL_AUTH_KEY],na[SL_AUTH_NONCE],nb[SL_AUTH_NONCE],nc[SL_AUTH_NONCE];
typedef struct {uint8_t p[SL_AUTH_MAX];size_t n;} wire;
static void init(void) {
    /* Deterministic test-only keys and challenges, never production secrets. */
    for(unsigned i=0;i<SL_AUTH_KEY;i++)key[i]=(uint8_t)(i+1);
    for(unsigned i=0;i<SL_AUTH_NONCE;i++){na[i]=(uint8_t)(i+1);nb[i]=(uint8_t)(i+22);nc[i]=(uint8_t)(i+43);}
}
static void vector(const sl_crypto *crypto) {
    uint8_t k[SL_AUTH_KEY]={0},tag[SL_AUTH_TAG];
    memset(k,0x0b,20);
    static const uint8_t expected[SL_AUTH_TAG]={
        0xb0,0x34,0x4c,0x61,0xd8,0xdb,0x38,0x53,0x5c,0xa8,0xaf,0xce,0xaf,0x0b,0xf1,0x2b,
        0x88,0x1d,0xc2,0x00,0xc9,0x83,0x3d,0xa7,0x26,0xe9,0x37,0x6c,0x2e,0x32,0xcf,0xf7};
    assert(crypto->hmac(k,(const uint8_t *)"Hi There",8,tag));
    assert(crypto->equal(tag,expected,sizeof tag));tag[0]^=1;assert(!crypto->equal(tag,expected,sizeof tag));
}
static sl_result receive(sl_auth *s,uint64_t time,const wire *w) {
    uint8_t p[SL_UDP_MAX];size_t n=0;sl_result r=sl_auth_receive(s,time,w->p,w->n,p,&n);
    if(r==SL_OK)assert(n>0);else assert(!n);
    return r;
}
static wire control(sl_auth *s,uint64_t now,uint8_t type) {
    wire w;assert(sl_auth_control(s,now,w.p,&w.n)==SL_OK);
    assert(w.p[4]==type && w.n==SL_AUTH_HEADER+SL_AUTH_TAG);return w;
}
static void handshake(sl_auth *a,sl_auth *b,uint64_t now,wire *oldhello,wire *oldproof) {
    wire hello=control(a,now,1);if(oldhello)*oldhello=hello;
    assert(receive(b,now,&hello)==SL_WAIT&&!b->established);
    wire lost=control(b,now,2);if(oldproof)*oldproof=lost; /* Deliberately drop first proof. */
    hello=control(b,now,1);assert(receive(a,now,&hello)==SL_WAIT&&!a->established);
    wire p=control(a,now,2);assert(receive(b,now,&p)==SL_WAIT&&b->established);
    p=control(b,now+50,2);assert(receive(a,now+50,&p)==SL_WAIT&&a->established);
    assert(sl_auth_control(a,now+50,p.p,&p.n)==SL_OK);
    assert(receive(b,now+50,&p)==SL_STALE); /* final proof replay cannot change state */
}
static wire data(sl_auth *s,uint64_t now,uint32_t f) {
    uint8_t raw[SL_UDP_MAX];sl_input input={(uint16_t)f,1,-1};
    size_t n=sl_encode(raw,s->session,s->player,f,&input,1);
    wire w;assert(sl_auth_input(s,now,raw,n,w.p,&w.n)==SL_OK);return w;
}
static void exchange(const sl_crypto *ca,const sl_crypto *cb) {
    sl_auth a,b;wire old_hello,old_proof;
    assert(sl_auth_init(&a,ca,sid,0,key,na,0)==SL_OK);
    assert(sl_auth_init(&b,cb,sid,1,key,nb,0)==SL_OK);
    uint8_t raw[SL_UDP_MAX],output[SL_AUTH_MAX];size_t n=sl_encode(raw,sid,0,0,(sl_input[]){{1,2,3}},1),out;
    assert(sl_auth_input(&a,0,raw,n,output,&out)==SL_WAIT);
    handshake(&a,&b,0,&old_hello,&old_proof);
    /* An established session cannot be replaced by a rebooted peer, even
       when that peer still knows the old shared key and session ID. */
    sl_auth rebooted;assert(sl_auth_init(&rebooted,cb,sid,1,key,nc,50)==SL_OK);
    wire reboot_hello=control(&rebooted,50,1);
    assert(receive(&a,51,&reboot_hello)==SL_STALE && a.established && !memcmp(a.peer,nb,sizeof nb));
    sl_auth_clear(&rebooted);
    wire legacy=old_hello;memcpy(legacy.p,"SLN2",4);
    assert(ca->hmac(key,legacy.p,legacy.n-SL_AUTH_TAG,legacy.p+legacy.n-SL_AUTH_TAG));
    assert(receive(&b,52,&legacy)==SL_BAD && b.established);
    wire first=data(&a,60,0);uint64_t previous=b.last_data;
    wire forged=first;forged.p[SL_AUTH_HEADER+2]^=1;
    assert(receive(&b,61,&forged)==SL_BAD && b.last_data==previous && b.rx_high==0);
    forged=first;forged.p[5]=1;assert(receive(&b,62,&forged)==SL_STALE);
    forged=first;forged.p[8]^=1;assert(receive(&b,63,&forged)==SL_STALE);
    forged=first;forged.p[40]^=1;assert(receive(&b,64,&forged)==SL_STALE);
    assert(receive(&a,65,&first)==SL_STALE); /* reflected direction */
    /* Even a packet signed by the authorized peer must carry valid inner role/session. */
    forged=first;forged.p[SL_AUTH_HEADER+12]=1;
    assert(ca->hmac(key,forged.p,forged.n-SL_AUTH_TAG,forged.p+forged.n-SL_AUTH_TAG));
    assert(receive(&b,65,&forged)==SL_BAD&&b.rx_high==0);
    forged=first;memcpy(forged.p+SL_AUTH_HEADER,"SL01",4);
    assert(ca->hmac(key,forged.p,forged.n-SL_AUTH_TAG,forged.p+forged.n-SL_AUTH_TAG));
    assert(receive(&b,65,&forged)==SL_BAD&&b.rx_high==0);
    assert(receive(&b,66,&first)==SL_OK&&b.rx_high==1);
    previous=b.last_data;assert(receive(&b,67,&first)==SL_STALE&&b.last_data==previous);
    wire second=data(&a,68,1),third=data(&a,69,2);
    assert(receive(&b,70,&third)==SL_OK);
    assert(receive(&b,71,&second)==SL_OK);assert(receive(&b,72,&second)==SL_STALE);
    wire fourth=data(&a,73,3),boundary_old,boundary_new,last;
    for(unsigned i=4;i<72;i++) {
        last=data(&a,73+i,i);
        if(i==7)boundary_old=last; /* seq 8; age 64 when seq 72 arrives */
        if(i==8)boundary_new=last; /* seq 9; age 63 */
    }
    assert(receive(&b,150,&last)==SL_OK);
    assert(receive(&b,151,&fourth)==SL_STALE);
    assert(receive(&b,151,&boundary_old)==SL_STALE);
    assert(receive(&b,151,&boundary_new)==SL_OK);
    assert(receive(&b,151,&boundary_new)==SL_STALE);
    assert(receive(&b,152,&old_hello)==SL_WAIT); /* no liveness refresh */
    assert(!sl_auth_expired(&b,5150,15000,5000));
    assert(sl_auth_expired(&b,5151,15000,5000)&&b.failed);
    assert(sl_auth_init(&b,cb,sid,1,key,nc,6000)==SL_OK);
    assert(receive(&b,6001,&first)==SL_STALE);
    assert(receive(&b,6002,&old_proof)==SL_STALE);
    assert(receive(&b,6003,&old_hello)==SL_WAIT&&!b.established);
    assert(sl_auth_expired(&b,21000,15000,5000));
    sl_auth_clear(&a);sl_auth_clear(&b);
    for(unsigned i=0;i<SL_AUTH_KEY;i++)assert(!a.key[i]&&!b.key[i]);
    /* Both peers explicitly establish a fresh session after stopping. */
    uint8_t new_key[SL_AUTH_KEY];memcpy(new_key,key,sizeof new_key);new_key[0]^=0x80;
    assert(sl_auth_init(&a,ca,sid+1,0,new_key,na,22000)==SL_OK);
    assert(sl_auth_init(&b,cb,sid+1,1,new_key,nc,22000)==SL_OK);
    assert(receive(&b,22000,&first)==SL_STALE);
    handshake(&a,&b,22000,NULL,NULL);
    assert(sl_auth_expired(&a,22051,0,5000)&&a.failed);
    for(unsigned i=0;i<SL_AUTH_KEY;i++)assert(!a.key[i]);
    sl_auth_clear(&b);
}
static void invalid_and_liveness(void) {
    sl_auth a,b;uint8_t same[SL_AUTH_KEY]={0},zero[SL_AUTH_NONCE]={0};
    assert(sl_auth_init(&a,&sl_test_openssl,sid,0,NULL,na,0)==SL_BAD);
    assert(sl_auth_init(&a,&sl_test_openssl,sid,0,same,na,0)==SL_BAD);
    assert(sl_auth_init(&a,&sl_test_openssl,sid,0,key,zero,0)==SL_BAD);
    assert(sl_auth_init(&a,&sl_test_openssl,sid,0,key,na,0)==SL_OK);
    uint8_t wrong_key[SL_AUTH_KEY];memcpy(wrong_key,key,sizeof wrong_key);wrong_key[0]^=1;
    assert(sl_auth_init(&b,&sl_test_openssl,sid,1,wrong_key,nb,0)==SL_OK);
    wire wrong=control(&a,0,1);assert(receive(&b,0,&wrong)==SL_BAD&&!b.established&&!b.proof_pending);
    assert(sl_auth_init(&a,&sl_test_openssl,sid,0,key,na,0)==SL_OK);
    assert(sl_auth_init(&b,&sl_test_openssl,sid,1,key,nb,0)==SL_OK);
    handshake(&a,&b,0,NULL,NULL);
    sl_lan lan;assert(sl_lan_init(&lan,sid,1,50)==SL_OK);
    wire w=data(&a,100,0);uint8_t p[SL_UDP_MAX];size_t n;
    assert(sl_auth_receive(&b,100,w.p,w.n,p,&n)==SL_OK);
    assert(sl_lan_receive(&lan,p,n,100)==SL_OK);
    /* Fresh authenticated packet sequence does not mean a new game frame. */
    for(uint64_t t=1000;t<=15000;t+=1000) {
        w=data(&a,t,0);assert(sl_auth_receive(&b,t,w.p,w.n,p,&n)==SL_OK);
        assert(sl_lan_receive(&lan,p,n,t)==SL_STALE);
        assert(!sl_auth_expired(&b,t,15000,5000));
    }
    assert(sl_lan_expired(&lan,15100,15000));
    a.tx_seq=UINT64_MAX-1;
    assert(sl_auth_input(&a,15100,p,n,w.p,&w.n)==SL_BAD&&a.failed);
    puts("Authenticated repeats cannot extend game progress timeout; sequence exhaustion fails closed");
}
int main(void) {
    init();vector(&sl_test_openssl);exchange(&sl_test_openssl,&sl_test_openssl);invalid_and_liveness();
#ifdef SL_TEST_MBEDTLS
    vector(&sl_mbedtls_crypto);
    exchange(&sl_test_openssl,&sl_mbedtls_crypto);
    exchange(&sl_mbedtls_crypto,&sl_test_openssl);
    sl_auth a,b;assert(sl_auth_init(&a,&sl_test_openssl,sid,0,key,na,0)==SL_OK);
    assert(sl_auth_init(&b,&sl_mbedtls_crypto,sid,0,key,na,0)==SL_OK);
    wire x=control(&a,0,1),y=control(&b,0,1);
    assert(x.n==y.n&&!memcmp(x.p,y.p,x.n));
    puts("OpenSSL and official ESP-IDF Mbed TLS: RFC 4231 vector, identical wire HMAC and bidirectional interoperability");
#endif
    puts("Handshake loss, fresh challenges, forged/session/direction/nonce rejection, peer reboot and legacy-version rejection, 64-packet replay window and liveness verified\nPASS");
    return 0;
}
