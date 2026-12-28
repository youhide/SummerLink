#define _POSIX_C_SOURCE 200809L
#include "party_secure.h"
#include "party_game.h"
#include "crypto_openssl.h"
#include "crypto_gcm_openssl.h"
#ifdef SL_TEST_MBEDTLS
#include "crypto_mbedtls.h"
#include "crypto_gcm_mbedtls.h"
#endif
#include <arpa/inet.h>
#include <assert.h>
#include <inttypes.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
static const char digits[]="0123456789abcdef";
static void hex(char *out,const uint8_t *bytes,size_t n){for(size_t i=0;i<n;i++){out[2*i]=digits[bytes[i]>>4];out[2*i+1]=digits[bytes[i]&15];}out[n*2]=0;}
static void unhex(const char *in,uint8_t *out,size_t n){
    assert(strlen(in)==2*n);
    for(size_t i=0;i<n;i++){
        const char *a=strchr(digits,in[i*2]),*b=strchr(digits,in[i*2+1]);
        assert(a&&b);out[i]=(uint8_t)((a-digits)*16+(b-digits));
    }
}
static uint64_t now(void){struct timespec t;assert(clock_gettime(CLOCK_MONOTONIC,&t)==0);return (uint64_t)t.tv_sec*1000+(uint64_t)t.tv_nsec/1000000;}
static void input(unsigned t,unsigned p,uint8_t out[4]){
    out[0]=(uint8_t)(((t+p)%3u==0u)?0x80u:0u);out[1]=0;
    out[2]=(uint8_t)((int)((t*7u+p*13u)%161u)-80);
    out[3]=(uint8_t)((int)((t*11u+p*17u)%161u)-80);
}
static void vector(unsigned t,uint8_t out[16]){for(unsigned p=0;p<4;p++)input(t,p,out+4*p);}
static size_t message(const sl_crypto *crypto,const uint8_t key[32],uint64_t session,unsigned role,
    const char *kind,unsigned tick,const uint8_t *payload,size_t n,uint8_t out[256]){
    char encoded[33];assert(n<=16);hex(encoded,payload,n);
    int count=snprintf((char*)out,256,"SLP1 %s %016" PRIx64 " %u %08x 0f %s",kind,session,role,tick,encoded);
    assert(count>0&&count+65<256);
    uint8_t tag[32];assert(crypto->hmac(key,out,(size_t)count,tag));out[count]=' ';hex((char*)out+count+1,tag,32);
    return (size_t)count+65;
}
static void send_packet(int fd,const uint8_t *p,size_t n){assert(send(fd,p,n,0)==(ssize_t)n);}
int main(int argc,char **argv){
    assert(argc==4);
    FILE *f=fopen(argv[1],"rb");assert(f);
    char profile[5],keyhex[65],sid[17],mask[3],extra;
    unsigned ticks,role,port;
    assert(fscanf(f,"%4s %16s %u %u %u %2s %64s",profile,sid,&ticks,&role,&port,mask,keyhex)==7);
    assert(fscanf(f," %c",&extra)==EOF&&fclose(f)==0);
    assert(!strcmp(profile,"SLP2")&&!strcmp(mask,"0f")&&ticks==32&&role<4&&port<4);
    uint8_t session_bytes[8],key[32],nonce[16];unhex(sid,session_bytes,8);unhex(keyhex,key,32);
    uint64_t session=0;for(unsigned i=0;i<8;i++)session=session<<8|session_bytes[i];
    f=fopen("/dev/urandom","rb");assert(f&&fread(nonce,1,16,f)==16&&fclose(f)==0);
    const sl_crypto *crypto=&sl_test_openssl;const sl_gcm *gcm=&sl_openssl_gcm;
#ifdef SL_TEST_MBEDTLS
    crypto=&sl_mbedtls_crypto;gcm=&sl_mbedtls_gcm;
#endif
    sl_party_secure link;assert(sl_party_secure_init(&link,crypto,gcm,session,role,key,nonce)==SL_OK);
    int fd=socket(AF_INET,SOCK_DGRAM,0);assert(fd>=0);
    unsigned local=(unsigned)strtoul(argv[2],0,10),hub=(unsigned)strtoul(argv[3],0,10);
    assert(local>=1024&&local<=65535&&hub>=1024&&hub<=65535);
    struct sockaddr_in a={0};a.sin_family=AF_INET;a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);a.sin_port=htons((uint16_t)local);assert(bind(fd,(struct sockaddr*)&a,sizeof a)==0);
    a.sin_port=htons((uint16_t)hub);assert(connect(fd,(struct sockaddr*)&a,sizeof a)==0);
    sl_party_game state;assert(sl_party_game_init(&state,15));
    uint64_t deadline=now()+5000,next_send=0;unsigned next=1,replay=0,forged=0;
    uint8_t wire[SL_PARTY_SECURE_MAX+1],plain[256],inner[256],vec[16],sample[4];
    size_t n,len;
    while(now()<deadline){
        uint64_t t=now();
        if(t>=next_send){
            next_send=t+25;
            if(sl_party_secure_control(&link,wire,&n)==SL_OK)send_packet(fd,wire,n);
            if(link.ready){
                if(next>1){
                    vector(next-1,vec);
                    n=message(crypto,key,session,role,"ack",next-1,vec,16,inner);
                    assert(sl_party_secure_seal(&link,inner,n,wire,&len)==SL_OK);send_packet(fd,wire,len);
                }
                if(next<=ticks){
                    input(next,port,sample);
                    n=message(crypto,key,session,role,"input",next,sample,4,inner);
                    assert(sl_party_secure_seal(&link,inner,n,wire,&len)==SL_OK);send_packet(fd,wire,len);
                }
            }
        }
        struct pollfd p={fd,POLLIN,0};int ready=poll(&p,1,4);assert(ready>=0);
        if(!ready)continue;
        ssize_t got=recv(fd,wire,sizeof wire,0);if(got<=0)continue;
        sl_result result=sl_party_secure_receive(&link,wire,(size_t)got,plain,&len);
        if(result==SL_STALE)replay++;
        if(result==SL_BAD)forged++;
        if(result!=SL_OK)continue;
        vector(next<=ticks?next:ticks,vec);
        const char *kind=next<=ticks?"bundle":"done";
        n=message(crypto,key,session,role,kind,next<=ticks?next:ticks,vec,16,inner);
        if(n!=len||!crypto->equal(inner,plain,n))continue;
        if(next<=ticks){
            assert(sl_party_game_step(&state,next,vec));next++;deadline=now()+5000;
        }else{
            uint8_t snapshot[28];char encoded[57];sl_party_game_snapshot(&state,snapshot);hex(encoded,snapshot,28);
            printf("SLP2 portable role %u: 32 ticks, state %s, replay %u, rejected %u\n",role,encoded,replay,forged);
            sl_party_secure_clear(&link);close(fd);return 0;
        }
    }
    sl_party_secure_clear(&link);close(fd);fputs("SLP2 portable peer timeout\n",stderr);return 2;
}
