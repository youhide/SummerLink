/* Test-only cooperating host endpoint. Actual portable SLN3 code and OpenSSL,
   no regional credentials or private game key files are passed to this process. */
#define _POSIX_C_SOURCE 200809L
#include "auth.h"
#include "crypto_openssl.h"
#ifdef SL_TEST_NATIVE_RELAY
#include "relay.h"
#include "provision.h"
#include <string.h>
#include <sys/stat.h>
#endif
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static uint64_t ms(void) {
    struct timespec t;
    assert(clock_gettime(CLOCK_MONOTONIC,&t)==0);
    return (uint64_t)t.tv_sec*1000+(uint64_t)t.tv_nsec/1000000;
}
static sl_input sample(unsigned player, unsigned frame) {
    return (sl_input){(uint16_t)(player*100+frame*17),(int8_t)frame,(int8_t)(-(int)frame)};
}
static void send_raw(int fd,const uint8_t *p,size_t n) {
    ssize_t count=send(fd,p,n,0);
    if(count<0)assert(errno==ECONNREFUSED||errno==EAGAIN||errno==EWOULDBLOCK||errno==EINTR);
    else assert((size_t)count==n);
}
#ifdef SL_TEST_NATIVE_RELAY
static sl_relay adapter;
static uint64_t current_time;
static void send_packet(int fd,const uint8_t *p,size_t n){
    uint8_t outer[SL_RELAY_MAX];size_t len;
    sl_result r=sl_relay_send(&adapter,current_time,p,n,outer,&len);
    if(r==SL_OK)send_raw(fd,outer,len);else assert(r==SL_WAIT);
}
static void admission(const char *path,unsigned role,uint64_t session){
    char line[256],room[17],sid[17],endpoint[32],keyhex[65],tag[7],kind[16];
    unsigned parsed_role;struct stat st;assert(stat(path,&st)==0&&(st.st_mode&077)==0);
    FILE *file=fopen(path,"r");assert(file&&fgets(line,sizeof line,file)&&fclose(file)==0);
    assert(sscanf(line,"%6s %15s %16s %16s %31s %u %64s",tag,kind,room,sid,endpoint,&parsed_role,keyhex)==7);
    assert(!strcmp(tag,"SLB1")&&!strcmp(kind,"credentials")&&parsed_role==role&&strtoull(sid,NULL,16)==session&&strlen(keyhex)==64);
    uint8_t key[32],nonce[16];memset(nonce,(int)role+11,sizeof nonce);
    for(unsigned i=0;i<32;i++){unsigned byte;assert(sscanf(keyhex+2*i,"%2x",&byte)==1);key[i]=(uint8_t)byte;}
    assert(sl_relay_init(&adapter,&sl_test_openssl,room,session,role,key,nonce,0)==SL_OK);
    sl_secure_clear(key,sizeof key);sl_secure_clear(keyhex,sizeof keyhex);sl_secure_clear(line,sizeof line);
}
#else
#define send_packet send_raw
#endif
int main(int argc,char **argv) {
#ifdef SL_TEST_NATIVE_RELAY
    assert(argc==6);
#else
    assert(argc==5);
#endif
    unsigned role=(unsigned)strtoul(argv[1],NULL,10);
    unsigned local=(unsigned)strtoul(argv[2],NULL,10);
    unsigned relay=(unsigned)strtoul(argv[3],NULL,10);
    uint64_t session=strtoull(argv[4],NULL,16);
    assert(role<2&&local>0&&local<=65535&&relay>0&&relay<=65535&&session);
    int fd=socket(AF_INET,SOCK_DGRAM,0);assert(fd>=0);
    struct sockaddr_in from={.sin_family=AF_INET,.sin_port=htons((uint16_t)local),.sin_addr.s_addr=htonl(INADDR_LOOPBACK)};
    struct sockaddr_in to={.sin_family=AF_INET,.sin_port=htons((uint16_t)relay),.sin_addr.s_addr=htonl(INADDR_LOOPBACK)};
    assert(bind(fd,(struct sockaddr*)&from,sizeof from)==0);
    assert(connect(fd,(struct sockaddr*)&to,sizeof to)==0);
    assert(fcntl(fd,F_SETFL,fcntl(fd,F_GETFL)|O_NONBLOCK)==0);
    /* Public test-only game key, independent of randomly provisioned role keys. */
    uint8_t key[SL_AUTH_KEY],nonce[SL_AUTH_NONCE];
    for(unsigned i=0;i<SL_AUTH_KEY;i++)key[i]=(uint8_t)(i+1);
    for(unsigned i=0;i<SL_AUTH_NONCE;i++)nonce[i]=(uint8_t)(i+1+role*33);
#ifdef SL_TEST_NATIVE_RELAY
    admission(argv[5],role,session);
#endif
    sl_auth auth;uint64_t start=ms(),next=0,done=0;
    assert(sl_auth_init(&auth,&sl_test_openssl,session,role,key,nonce,0)==SL_OK);
    unsigned seen=0,bad=0,replay=0,received=0;
    while(ms()-start<12000) {
        uint64_t now=ms()-start;
        uint8_t p[SL_AUTH_MAX];size_t n=0;
#ifdef SL_TEST_NATIVE_RELAY
        current_time=now;
        uint8_t outer[SL_RELAY_MAX+1];size_t outer_len=0;
        sl_result tick=sl_relay_tick(&adapter,now,outer,&outer_len);
        if(tick==SL_OK)send_raw(fd,outer,outer_len);else assert(tick==SL_WAIT);
#endif
        sl_result result=sl_auth_control(&auth,now,p,&n);
        if(result==SL_OK)send_packet(fd,p,n);else assert(result==SL_WAIT);
        for(unsigned i=0;i<32;i++) {
#ifdef SL_TEST_NATIVE_RELAY
            ssize_t count=recv(fd,outer,sizeof outer,0);
#else
            ssize_t count=recv(fd,p,sizeof p,0);
#endif
            if(count<0){assert(errno==EAGAIN||errno==EWOULDBLOCK||errno==ECONNREFUSED||errno==EINTR);break;}
#ifdef SL_TEST_NATIVE_RELAY
            sl_result received_outer=sl_relay_receive(&adapter,now,outer,(size_t)count,p,&outer_len);
            assert(adapter.phase!=SL_RELAY_FAILED);
            if(received_outer!=SL_OK)continue;
            count=(ssize_t)outer_len;
#endif
            uint8_t out[SL_UDP_MAX];size_t len=0;
            result=sl_auth_receive(&auth,now,p,(size_t)count,out,&len);
            if(result==SL_OK){
                sl_input_packet decoded;assert(sl_decode_inputs(session,1-role,out,len,&decoded)==SL_OK);
                for(unsigned j=0;j<decoded.count;j++){
                    unsigned frame=decoded.first+j;assert(frame<16);
                    sl_input expected=sample(1-role,frame), got=decoded.input[j];
                    assert(expected.buttons==got.buttons&&expected.x==got.x&&expected.y==got.y);
                    seen|=1u<<frame;
                }
                received++;
            }else{
                assert(len==0&&!auth.failed);
                if(p[4]==3&&auth.established&&result==SL_BAD)bad++;
                if(p[4]==3&&auth.established&&result==SL_STALE)replay++;
            }
        }
        if(auth.established&&now>=next) {
            next=now+100;
            for(unsigned first=0;first<16;first+=8){
                sl_input inputs[8];for(unsigned i=0;i<8;i++)inputs[i]=sample(role,first+i);
                uint8_t plain[SL_UDP_MAX];size_t len=sl_encode(plain,session,role,first,inputs,8);
                assert(len&&sl_auth_input(&auth,now,plain,len,p,&n)==SL_OK);
                /* Regional adapter signs fresh outer sequence each time.
                   End-to-end auth must still reject the corrupt tag/replay. */
                p[n-1]^=1;send_packet(fd,p,n);p[n-1]^=1;
                send_packet(fd,p,n);send_packet(fd,p,n);
            }
        }
        if(seen==0xffffu&&bad&&replay){if(!done)done=now;if(now-done>=500)break;}
        struct timespec pause={.tv_sec=0,.tv_nsec=5000000};nanosleep(&pause,NULL);
    }
    assert(auth.established&&seen==0xffffu&&bad&&replay&&received>=2);
    printf("role %u: 16 inputs verified, %u forged game tags and %u inner replays rejected\n",role,bad,replay);
#ifdef SL_TEST_NATIVE_RELAY
    assert(adapter.phase==SL_RELAY_READY);sl_relay_clear(&adapter);
#endif
    sl_auth_clear(&auth);close(fd);return 0;
}
