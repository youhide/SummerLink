#define _POSIX_C_SOURCE 200809L
#include "remote.h"
#include "crypto_openssl.h"
#include "crypto_gcm_openssl.h"
#ifdef SL_REMOTE_MBEDTLS
#include "crypto_mbedtls.h"
#include "crypto_gcm_mbedtls.h"
#endif
#include <assert.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>

static const uint64_t session=UINT64_C(0x1a2b3c4d5e6f7890);
static uint8_t key[32],nonce[2][16];
static bool zero(const uint8_t *p,size_t n){for(size_t i=0;i<n;i++)if(p[i])return false;return true;}
static void expect_hex(const uint8_t *p,size_t n,const char *hex){
    for(size_t i=0;i<n;i++){unsigned v=0;assert(sscanf(hex+i*2,"%2x",&v)==1&&p[i]==v);}
}
static void gcm_vector(const sl_gcm *g){
    uint8_t k[32]={0},iv[12]={0},plain[16]={0},cipher[16],tag[16],decoded[16];
    assert(g->seal(k,iv,NULL,0,plain,sizeof plain,cipher,tag));
    expect_hex(cipher,sizeof cipher,"cea7403d4d606b6e074ec5d3baf39d18");
    expect_hex(tag,sizeof tag,"d0d1c8a799996bf0265b98b5d48ab919");
    assert(g->open(k,iv,NULL,0,cipher,sizeof cipher,tag,decoded)&&zero(decoded,sizeof decoded));
    tag[0]^=1;memset(decoded,0xff,sizeof decoded);
    assert(!g->open(k,iv,NULL,0,cipher,sizeof cipher,tag,decoded)&&zero(decoded,sizeof decoded));
}
static void sockets(int fd[2]){
    struct sockaddr_in addr[2];
    for(unsigned i=0;i<2;i++){
        fd[i]=socket(AF_INET,SOCK_DGRAM,0);assert(fd[i]>=0);
        addr[i]=(struct sockaddr_in){.sin_family=AF_INET,.sin_addr.s_addr=htonl(INADDR_LOOPBACK)};
        assert(bind(fd[i],(struct sockaddr*)&addr[i],sizeof addr[i])==0);
        socklen_t len=sizeof addr[i];assert(getsockname(fd[i],(struct sockaddr*)&addr[i],&len)==0);
        struct timeval timeout={.tv_sec=1};
        assert(setsockopt(fd[i],SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof timeout)==0);
    }
    for(unsigned i=0;i<2;i++)assert(connect(fd[i],(struct sockaddr*)&addr[1-i],sizeof addr[i])==0);
}
static size_t datagram(int fd[2],unsigned role,const uint8_t *wire,size_t n,uint8_t received[SL_REMOTE_MAX]){
    assert(send(fd[role],wire,n,0)==(ssize_t)n);
    ssize_t got=recv(fd[1-role],received,SL_REMOTE_MAX,0);
    assert(got==(ssize_t)n&&!memcmp(wire,received,n));return (size_t)got;
}
static void init_pair(sl_remote r[2],unsigned generation0,unsigned generation1){
    for(unsigned i=0;i<2;i++){
        uint8_t fresh[16];for(unsigned j=0;j<16;j++)fresh[j]=(uint8_t)(nonce[i][j]+(i?generation1:generation0));
#ifdef SL_REMOTE_MBEDTLS
        const sl_crypto *crypto=i?&sl_mbedtls_crypto:&sl_test_openssl;
        const sl_gcm *gcm=i?&sl_mbedtls_gcm:&sl_openssl_gcm;
#else
        const sl_crypto *crypto=&sl_test_openssl;const sl_gcm *gcm=&sl_openssl_gcm;
#endif
        assert(sl_remote_init(&r[i],crypto,gcm,session,i,key,fresh,0)==SL_OK);
    }
}
static uint64_t handshake(sl_remote r[2],int fd[2]){
    uint64_t now=0;
    for(;now<5000;now+=50){
        for(unsigned p=0;p<2;p++){
            uint8_t wire[SL_REMOTE_MAX],got[SL_REMOTE_MAX],plain[SL_UDP_MAX];size_t n,len;
            sl_result z=sl_remote_control(&r[p],now,wire,&n);
            if(z==SL_WAIT)continue;
            assert(z==SL_OK);
            size_t bytes=datagram(fd,p,wire,n,got);
            z=sl_remote_receive(&r[1-p],now,got,bytes,plain,&len);
            assert((z==SL_WAIT||z==SL_STALE)&&len==0);
        }
        if(r[0].ready&&r[1].ready)return now+50;
    }
    assert(!"handshake timed out");return 0;
}
static size_t input(unsigned role,uint32_t frame,uint8_t p[SL_UDP_MAX]){
    sl_input sample={(uint16_t)(0xab00u+frame),(int8_t)frame,(int8_t)(-((int)frame))};
    return sl_encode(p,session,role,frame,&sample,1);
}
static void no_downgrade(sl_remote *remote){
    sl_auth lan;
    assert(sl_auth_init(&lan,&sl_test_openssl,session,0,key,nonce[0],0)==SL_OK);
    uint8_t wire[SL_AUTH_MAX],out[SL_UDP_MAX];size_t n,len;
    assert(sl_auth_control(&lan,0,wire,&n)==SL_OK);
    assert(sl_remote_receive(remote,0,wire,n,out,&len)==SL_BAD&&!len&&!remote->ready);
    sl_auth_clear(&lan);
}
int main(void){
    for(unsigned i=0;i<32;i++)key[i]=(uint8_t)(i+1);
    for(unsigned j=0;j<16;j++){nonce[0][j]=(uint8_t)(j+1);nonce[1][j]=(uint8_t)(j+33);}
    gcm_vector(&sl_openssl_gcm);
#ifdef SL_REMOTE_MBEDTLS
    gcm_vector(&sl_mbedtls_gcm);
#endif
    int fd[2];sockets(fd);
    sl_remote r[2];init_pair(r,0,0);
    expect_hex(r[0].auth.key,32,"91636f79df87ba08935ad3c450d1f44b24e5e5d064716542f2b10985b3fa142b");
    no_downgrade(&r[1]);
    uint8_t plain[SL_UDP_MAX],wire[SL_REMOTE_MAX],out[SL_UDP_MAX];size_t n=input(0,0,plain),bytes,len;
    assert(sl_remote_input(&r[0],0,plain,n,wire,&bytes)==SL_WAIT&&!bytes);
    uint64_t now=handshake(r,fd);
    expect_hex(r[0].tx_key,32,"7660c1fc7d18f28fa3af8ef1a7ecd09c377bf89d39c0889c88caa696693d6e14");
    expect_hex(r[1].tx_key,32,"176325a69cb200c5d7e1c0da54b392ed21545d34d62b1417a73153b51f32bdb7");
    assert(!memcmp(r[0].tx_key,r[1].rx_key,32)&&!memcmp(r[1].tx_key,r[0].rx_key,32)&&memcmp(r[0].tx_key,r[1].tx_key,32));
    assert(zero(r[0].master,32)&&zero(r[1].master,32));
    /* Save first record to ensure a new transcript rejects old encrypted data. */
    uint8_t old[SL_REMOTE_MAX],old_key[32];size_t old_len;
    assert(sl_remote_input(&r[0],now,plain,n,old,&old_len)==SL_OK);
    memcpy(old_key,r[0].tx_key,32);
    assert(memcmp(old,SL_REMOTE_MAGIC,4)==0);
    assert(memcmp(old+SL_REMOTE_HEADER,SL_AUTH_MAGIC,4)!=0);
    /* The same authenticated plaintext inner input is not a permitted remote datagram. */
    sl_auth copy=r[0].auth;uint8_t inner[SL_AUTH_MAX];size_t inner_len;
    assert(sl_auth_input(&copy,now,plain,n,inner,&inner_len)==SL_OK);
    assert(sl_remote_receive(&r[1],now,inner,inner_len,out,&len)==SL_BAD&&!len);
    sl_auth_clear(&copy);
    /* Every byte authenticated, including header/session/role/sequence. A
       forged high sequence cannot advance the receiver or hide valid input. */
    for(size_t i=0;i<old_len;i++){
        memcpy(wire,old,old_len);wire[i]^=1;
        assert(sl_remote_receive(&r[1],now,wire,old_len,out,&len)==SL_BAD&&!len&&!r[1].auth.rx_high);
    }
    for(size_t i=0;i<old_len;i++)assert(sl_remote_receive(&r[1],now,old,i,out,&len)==SL_BAD&&!len);
    assert(sl_remote_receive(&r[0],now,old,old_len,out,&len)==SL_BAD&&!len);
    /* Construct a valid GCM outer record for an inconsistent inner sequence;
       rejection must occur before the SLN3 replay window is modified. */
    memcpy(wire,old,SL_REMOTE_HEADER);wire[23]=3;
    uint8_t iv[12]={0};iv[11]=3;
    assert(r[0].gcm.seal(r[0].tx_key,iv,wire,SL_REMOTE_HEADER,inner,inner_len,wire+SL_REMOTE_HEADER,wire+SL_REMOTE_HEADER+inner_len));
    assert(sl_remote_receive(&r[1],now,wire,SL_REMOTE_HEADER+inner_len+SL_REMOTE_TAG,out,&len)==SL_BAD&&!len&&!r[1].auth.rx_high);
    /* The deliberate contradictory record used a test-only nonce 3; use a
       fresh transcript for normal sequence traffic rather than reuse that IV. */
    sl_remote_clear(&r[0]);sl_remote_clear(&r[1]);init_pair(r,1,1);now=handshake(r,fd);
    assert(memcmp(r[0].tx_key,old_key,32));
    assert(sl_remote_receive(&r[1],now,old,old_len,out,&len)==SL_BAD&&!len&&!r[1].auth.rx_high);
    unsigned delivered=0,replayed=0;uint8_t aged[SL_REMOTE_MAX];size_t aged_len=0;
    for(unsigned block=0;block<64;block++){
        for(unsigned p=0;p<2;p++){
            uint8_t records[8][SL_REMOTE_MAX];size_t lengths[8];
            for(unsigned f=0;f<8;f++){
                n=input(p,block*8+f,plain);
                assert(sl_remote_input(&r[p],now,plain,n,records[f],&lengths[f])==SL_OK);
                if(!block&&!p&&!f){aged_len=lengths[f];memcpy(aged,records[f],aged_len);}
            }
            /* Reorder within window and attempt duplicate delivery. */
            for(int f=7;f>=0;f--){
                bytes=datagram(fd,p,records[f],lengths[f],wire);
                assert(sl_remote_receive(&r[1-p],now,wire,bytes,out,&len)==SL_OK);
                n=input(p,block*8+(unsigned)f,plain);assert(len==n&&!memcmp(out,plain,n));delivered++;
                assert(sl_remote_receive(&r[1-p],now,wire,bytes,out,&len)==SL_STALE&&!len);replayed++;
            }
        }
        now++;
    }
    assert(delivered==1024&&replayed==1024&&aged_len);
    assert(sl_remote_receive(&r[1],now,aged,aged_len,out,&len)==SL_STALE&&!len);
    /* A retry of the same input is sealed with a new record counter, never
       with the old GCM IV. Inner replay protection remains independent. */
    uint8_t retry[SL_REMOTE_MAX];size_t retry_len;
    n=input(0,511,plain);
    assert(sl_remote_input(&r[0],now,plain,n,wire,&bytes)==SL_OK);
    assert(sl_remote_input(&r[0],now,plain,n,retry,&retry_len)==SL_OK);
    assert(bytes==retry_len&&memcmp(wire+16,retry+16,8)&&memcmp(wire+SL_REMOTE_HEADER,retry+SL_REMOTE_HEADER,bytes-SL_REMOTE_HEADER));
    assert(sl_remote_receive(&r[1],now,wire,bytes,out,&len)==SL_OK);
    assert(sl_remote_receive(&r[1],now,retry,retry_len,out,&len)==SL_OK);
    /* A unilateral peer reboot cannot replace the established runtime. */
    sl_remote restarted;uint8_t new_nonce[16];memset(new_nonce,0x9a,sizeof new_nonce);
    assert(sl_remote_init(&restarted,&sl_test_openssl,&sl_openssl_gcm,session,0,key,new_nonce,now)==SL_OK);
    assert(sl_remote_control(&restarted,now,wire,&bytes)==SL_OK);
    assert(sl_remote_receive(&r[1],now,wire,bytes,out,&len)==SL_STALE&&!len&&r[1].ready);
    assert(sl_remote_receive(&restarted,now,old,old_len,out,&len)==SL_BAD&&!len&&!restarted.ready);
    sl_remote_clear(&restarted);
    /* Record exhaustion never wraps, silently reuses a nonce or preserves keys. */
    r[0].auth.tx_seq=SL_REMOTE_RECORD_LIMIT-1;
    n=input(0,1000,plain);assert(sl_remote_input(&r[0],now,plain,n,wire,&bytes)==SL_OK);
    assert(sl_remote_receive(&r[1],now,wire,bytes,out,&len)==SL_OK&&len==n);
    assert(sl_remote_input(&r[0],now,plain,n,wire,&bytes)==SL_BAD&&!bytes&&r[0].failed);
    assert(zero(r[0].tx_key,32)&&zero(r[0].rx_key,32)&&zero(r[0].auth.key,32));
    assert(sl_remote_expired(&r[1],now+5000,60000,5000)&&zero(r[1].tx_key,32)&&zero(r[1].rx_key,32));
    /* Fixture-only KDF sensitivity: independently vary each challenge.
       No encrypted record is emitted with either reused fixture nonce. */
    init_pair(r,1,0);(void)handshake(r,fd);
    assert(memcmp(r[0].tx_key,old_key,32));sl_remote_clear(&r[0]);sl_remote_clear(&r[1]);
    init_pair(r,0,1);(void)handshake(r,fd);
    assert(memcmp(r[0].tx_key,old_key,32));sl_remote_clear(&r[0]);sl_remote_clear(&r[1]);
    close(fd[0]);close(fd[1]);
    printf("SLE1 encrypted UDP: %u delivered, %u replays; tamper/truncation/role/session/downgrade, fresh transcript, sequence binding and exhaustion: PASS\n",delivered,replayed);
#ifdef SL_REMOTE_MBEDTLS
    puts("OpenSSL and official Mbed TLS AES-256-GCM/HMAC direction interoperability: PASS");
#endif
}
