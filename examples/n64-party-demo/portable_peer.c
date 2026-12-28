/* Native-emulator test adapter: the same portable mailbox/crypto bridge
 * that the optional PARTY firmware uses, connected to fixture stdio. */
#define _POSIX_C_SOURCE 200809L
#include "party_bridge.h"
#include "host.h"
#include "crypto_openssl.h"
#include "crypto_gcm_openssl.h"
#ifdef SL_TEST_MBEDTLS
#include "crypto_mbedtls.h"
#include "crypto_gcm_mbedtls.h"
#endif
#include <arpa/inet.h>
#include <assert.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
static const char digits[]="0123456789abcdef";
static void hex(char *out,const uint8_t *bytes,size_t n){for(size_t i=0;i<n;i++){out[2*i]=digits[bytes[i]>>4];out[2*i+1]=digits[bytes[i]&15];}out[2*n]=0;}
static void unhex(const char *in,uint8_t *out,size_t n){
    assert(strlen(in)==n*2);
    for(size_t i=0;i<n;i++){
        const char *a=strchr(digits,in[i*2]),*b=strchr(digits,in[i*2+1]);assert(a&&b);
        out[i]=(uint8_t)((a-digits)*16+(b-digits));
    }
}
static uint64_t now(void){struct timespec t;assert(clock_gettime(CLOCK_MONOTONIC,&t)==0);return (uint64_t)t.tv_sec*1000+(uint64_t)t.tv_nsec/1000000;}
/* Synthetic FTDI transport boundary, real production PARTY host parser and
 * dispatch code. The external Python adapter translates the resulting raw
 * SLP4 USB payload into Gopher64's official virtual SC64 TCP framing. */
static const uint8_t device[]={18,1,0,2,0,0,0,64,3,4,0x14,0x60,0,9,1,2,3,1};
static const uint8_t config[]={9,2,32,0,1,1,0,0x80,250,9,4,0,0,2,0xff,0xff,0xff,0,7,5,0x85,2,64,0,0,7,5,0x03,2,64,0,0};
static void mock_in(sl_host *h,const uint8_t *p,size_t n){
    while(n){uint8_t data[64]={0x20,0x60};size_t take=n>62?62:n;memcpy(data+2,p,take);
        assert(sl_host_in(h,h->epoch,now(),data,take+2)==SL_OK);p+=take;n-=take;}
}
static void mock_probe(sl_host *h){
    sl_host_init(h);uint64_t t=now();
    assert(sl_host_attach(h,device,sizeof device,config,sizeof config,t,1000)==SL_OK);
    while(h->state==SL_HOST_RESET){
        sl_hs_op op;assert(sl_host_control_next(h,h->epoch,t,&op)==SL_OK);
        uint8_t status[]={h->handshake.state==SL_HS_WAIT_HIGH?0x20:0,0x60};
        assert(sl_host_control_done(h,h->epoch,op.token,t,true,op.length?status:NULL,op.length)==SL_OK);
    }
    const uint8_t id[]={'C','M','P','v',0,0,0,4,'S','C','v','2'};
    const uint8_t version[]={'C','M','P','V',0,0,0,8,0,2,0,18,0,0,0,7};
    uint64_t token;const uint8_t *wire;size_t n;
    assert(sl_host_next_out(h,h->epoch,now(),5000,&token,&wire,&n)==SL_OK&&n==12&&!memcmp(wire,"CMDv",4));
    assert(sl_host_out_done(h,h->epoch,token,now(),true,n)==SL_OK);mock_in(h,id,sizeof id);
    assert(sl_host_next_out(h,h->epoch,now(),5000,&token,&wire,&n)==SL_OK&&n==12&&!memcmp(wire,"CMDV",4));
    assert(sl_host_out_done(h,h->epoch,token,now(),true,n)==SL_OK);mock_in(h,version,sizeof version);
    assert(h->state==SL_HOST_READ_ONLY);
}
static void drain(sl_host *h,sl_party_bridge *bridge){
    uint8_t wire[SL_PARTY_CART_WIRE];
    for(unsigned i=0;i<2;i++){
        sl_result r=sl_host_take_party(h,wire);
        if(r==SL_WAIT)break;
        assert(r==SL_OK&&sl_party_bridge_local(bridge,wire,sizeof wire,now())==SL_OK);
    }
}
static void local(sl_host *host,sl_party_bridge *bridge,const char *kind,unsigned tick,unsigned type,size_t size){
    char line[128],tag[16],data[57],end;unsigned got;
    assert(fgets(line,sizeof line,stdin));
    assert(sscanf(line,"%15s %u %56[0-9a-f]%c",tag,&got,data,&end)==4&&end=='\n'&&!strcmp(tag,kind)&&got==tick);
    uint8_t payload[28],packet[12+SL_PARTY_CART_WIRE]={'P','K','T','U',0,0,0,4+SL_PARTY_CART_WIRE,2,0,0,SL_PARTY_CART_WIRE};
    unhex(data,payload,size);
    assert(sl_party_cart_encode(packet+12,bridge->secure.session,bridge->port,bridge->mask,type,tick,payload,size));
    mock_in(host,packet,sizeof packet);
    if(host->party_enabled)drain(host,bridge);
}
int main(int argc,char **argv){
    assert(argc==4);
    FILE *f=fopen(argv[1],"rb");assert(f);
    char profile[5],keyhex[65],sid[17],mask[3],extra;unsigned ticks,role,port;
    assert(fscanf(f,"%4s %16s %u %u %u %2s %64s",profile,sid,&ticks,&role,&port,mask,keyhex)==7);
    assert(fscanf(f," %c",&extra)==EOF&&fclose(f)==0);
    assert(!strcmp(profile,"SLP2")&&!strcmp(mask,"0f")&&ticks==32&&role<4&&port<4);
    uint8_t sb[8],key[32],nonce[16];unhex(sid,sb,8);unhex(keyhex,key,32);
    uint64_t session=0;for(unsigned i=0;i<8;i++)session=session<<8|sb[i];
    f=fopen("/dev/urandom","rb");assert(f&&fread(nonce,1,16,f)==16&&fclose(f)==0);
    const sl_crypto *crypto=&sl_test_openssl;const sl_gcm *gcm=&sl_openssl_gcm;
#ifdef SL_TEST_MBEDTLS
    crypto=&sl_mbedtls_crypto;gcm=&sl_mbedtls_gcm;
#endif
    sl_party_bridge bridge;assert(sl_party_bridge_init(&bridge,crypto,gcm,session,role,port,15,ticks,key,nonce,now())==SL_OK);
    sl_host host;mock_probe(&host);
    assert(sl_host_prepare_party(&host,session,2,port,15)==SL_OK);
    local(&host,&bridge,"offer",1,SL_PARTY_OFFER,4);assert(sl_host_game_ready(&host));
    int fd=socket(AF_INET,SOCK_DGRAM,0);assert(fd>=0);
    unsigned own=(unsigned)strtoul(argv[2],0,10),hub=(unsigned)strtoul(argv[3],0,10);
    assert(own>=1024&&own<=65535&&hub>=1024&&hub<=65535);
    struct sockaddr_in a={0};a.sin_family=AF_INET;a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);a.sin_port=htons((uint16_t)own);assert(bind(fd,(struct sockaddr*)&a,sizeof a)==0);
    a.sin_port=htons((uint16_t)hub);assert(connect(fd,(struct sockaddr*)&a,sizeof a)==0);
    uint8_t wire[SL_PARTY_SECURE_MAX+1],cart[SL_PARTY_CART_WIRE];size_t n;
    while(!bridge.done&&!bridge.failed){
        sl_result r=sl_party_bridge_tick(&bridge,now(),wire,&n);
        if(r==SL_BAD)break;
        if(r==SL_OK)assert(send(fd,wire,n,0)==(ssize_t)n);
        struct pollfd p={fd,POLLIN,0};int ready=poll(&p,1,4);assert(ready>=0);
        if(ready){
            ssize_t got=recv(fd,wire,sizeof wire,0);
            if(got>0&&sl_party_bridge_receive(&bridge,wire,(size_t)got,now())==SL_BAD)break;
        }
        if(bridge.secure.ready&&!host.party_enabled){
            assert(sl_host_arm_party(&host,session,2,port,15)==SL_OK);drain(&host,&bridge);
        }
        r=sl_party_bridge_delivery(&bridge,cart);
        if(r==SL_BAD)break;
        if(r==SL_OK){
            assert(sl_host_queue_party(&host,cart)==SL_OK);
            sl_party_bridge_delivered(&bridge);
            const uint8_t *command;uint64_t token;size_t cmd_len;
            assert(sl_host_next_out(&host,host.epoch,now(),5000,&token,&command,&cmd_len)==SL_OK&&cmd_len==60&&!memcmp(command,"CMDU",4));
            unsigned kind;uint32_t tick;const uint8_t *data;
            assert(sl_party_cart_decode(command+12,cmd_len-12,session,port,15,&kind,&tick,&data));
            assert(sl_host_out_done(&host,host.epoch,token,now(),true,cmd_len)==SL_OK);
            if(kind==SL_PARTY_BUNDLE){
                char text[33];hex(text,data,16);printf("bundle %u %s\n",tick,text);fflush(stdout);
                local(&host,&bridge,"applied",tick,SL_PARTY_RECEIPT,28);
                if(tick<ticks)local(&host,&bridge,"offer",tick+1,SL_PARTY_OFFER,4);
            }else{
                assert(kind==SL_PARTY_END);puts("done");fflush(stdout);
                local(&host,&bridge,"terminal",tick,SL_PARTY_TERMINAL,28);
            }
        }
    }
    bool ok=bridge.done&&!bridge.failed;
    if(ok){char snap[57];hex(snap,bridge.snapshot,28);fprintf(stderr,"SLP2 portable bridge role %u: 32 native receipts, mock FTDI terminal confirmed, state %s\n",role,snap);}
    else fputs("SLP2 portable bridge terminal failure\n",stderr);
    sl_party_bridge_clear(&bridge);close(fd);return ok?0:2;
}
