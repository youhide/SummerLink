/* Real Linux process endpoint: exactly the firmware's SLR2/SLE1 and
 * Stadium nonblocking bridge. Synthetic fixture keys only; no retail ROM. */
#define _POSIX_C_SOURCE 200809L
#include "relay.h"
#include "stadium_bridge.h"
#include "crypto_openssl.h"
#include "crypto_gcm_openssl.h"
#include "provision.h"
#ifdef SL_TEST_MBEDTLS
#include "crypto_mbedtls.h"
#include "crypto_gcm_mbedtls.h"
#endif
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
static uint64_t tick(void){
    struct timespec t;assert(clock_gettime(CLOCK_MONOTONIC,&t)==0);
    return (uint64_t)t.tv_sec*1000+(uint64_t)t.tv_nsec/1000000;
}
static unsigned dropped,forged,replayed,encrypted,received;
static void send_outer(int fd,const uint8_t *p,size_t n){
    ssize_t sent=send(fd,p,n,0);
    if(sent<0)assert(errno==EAGAIN||errno==EWOULDBLOCK||errno==ECONNREFUSED||errno==EINTR);
    else assert((size_t)sent==n);
}
static void route(int fd,sl_relay *relay,uint64_t now,const uint8_t *p,size_t n){
    uint8_t outer[SL_RELAY_MAX];size_t size;
    sl_result r=sl_relay_send_encrypted(relay,now,p,n,outer,&size);
    if(r==SL_OK)send_outer(fd,outer,size);
    else assert(r==SL_WAIT);
}
static void semantic_route(int fd,sl_relay *relay,sl_remote *remote,uint64_t now,const uint8_t *p,size_t n){
    uint8_t wire[SL_REMOTE_MAX];size_t len;
    assert(sl_remote_stadium_semantic(remote,now,p,n,wire,&len)==SL_OK&&len==SL_REMOTE_MAX);
    assert(!memcmp(wire,SL_REMOTE_MAGIC,4)&&wire[5]==0);
    /* Never permit the inner plaintext semantic magic through the outer
       relay. The source fixture deliberately corrupts/replays sealed data. */
    if(++encrypted%7==0){dropped++;return;}
    if(encrypted%11==0){wire[len-1]^=1;route(fd,relay,now,wire,len);wire[len-1]^=1;}
    route(fd,relay,now,wire,len);
    if(encrypted%5==0)route(fd,relay,now,wire,len);
}
static void role_file(sl_relay *relay,const sl_crypto *crypto,const char *path,unsigned role,uint64_t session,unsigned port){
    struct stat st;assert(stat(path,&st)==0&&(st.st_mode&077)==0);
    char line[256],tag[7],kind[16],room[17],sid[17],endpoint[32],keyhex[65];
    unsigned parsed;FILE *f=fopen(path,"r");assert(f&&fgets(line,sizeof line,f)&&fclose(f)==0);
    assert(sscanf(line,"%6s %15s %16s %16s %31s %u %64s",tag,kind,room,sid,endpoint,&parsed,keyhex)==7);
    char expected[32];snprintf(expected,sizeof expected,"127.0.0.1:%u",port);
    assert(!strcmp(tag,"SLB3")&&!strcmp(kind,"credentials")&&parsed==role&&strtoull(sid,0,16)==session&&
        !strcmp(endpoint,expected)&&strlen(keyhex)==64);
    uint8_t key[32],nonce[16];memset(nonce,(int)role+11,sizeof nonce);
    for(unsigned i=0;i<32;i++){unsigned value;assert(sscanf(keyhex+2*i,"%2x",&value)==1);key[i]=(uint8_t)value;}
    assert(sl_relay_init_stadium_encrypted(relay,crypto,room,session,role,key,nonce,0)==SL_OK);
    sl_secure_clear(key,sizeof key);sl_secure_clear(keyhex,sizeof keyhex);sl_secure_clear(line,sizeof line);
}
int main(int argc,char **argv){
    assert(argc==6);
    unsigned role=(unsigned)strtoul(argv[1],0,10),local=(unsigned)strtoul(argv[2],0,10),port=(unsigned)strtoul(argv[3],0,10);
    uint64_t session=strtoull(argv[4],0,16);assert(role<2&&local>1023&&local<=65535&&port>1023&&port<=65535&&session);
    const sl_crypto *crypto=&sl_test_openssl;const sl_gcm *gcm=&sl_openssl_gcm;
#ifdef SL_TEST_MBEDTLS
    crypto=&sl_mbedtls_crypto;gcm=&sl_mbedtls_gcm;
#endif
    int fd=socket(AF_INET,SOCK_DGRAM,0);assert(fd>=0);
    struct sockaddr_in a={.sin_family=AF_INET,.sin_port=htons((uint16_t)local),.sin_addr.s_addr=htonl(INADDR_LOOPBACK)};
    assert(bind(fd,(struct sockaddr*)&a,sizeof a)==0);a.sin_port=htons((uint16_t)port);
    assert(connect(fd,(struct sockaddr*)&a,sizeof a)==0&&fcntl(fd,F_SETFL,O_NONBLOCK)==0);
    sl_relay relay;role_file(&relay,crypto,argv[5],role,session,port);
    sl_remote remote;uint8_t key[32],nonce[16];
    /* Deterministic fixture-only keys must differ between cold sessions. */
    for(unsigned i=0;i<32;i++)key[i]=(uint8_t)(i+1+(uint8_t)(session>>56));
    for(unsigned i=0;i<16;i++)nonce[i]=(uint8_t)(i+1+role*33);
    assert(sl_remote_init_stadium(&remote,crypto,gcm,session,role,key,nonce,0)==SL_OK);
    sl_secure_clear(key,sizeof key);
    sl_stadium_bridge bridge;bool bridge_started=false,menu_received=false,local_phase=false,local_action=false,ended=false;
    unsigned decisions=0;uint64_t start=tick(),next_menu=0,ready_at=0,done=0;
    while(tick()-start<30000){
        uint64_t now=tick()-start;uint8_t outer[SL_RELAY_MAX+1],wire[SL_REMOTE_MAX],inner[SL_STADIUM_WIRE_MAX];size_t n;
        sl_result r=sl_relay_tick(&relay,now,outer,&n);
        if(r==SL_OK)send_outer(fd,outer,n);else assert(r==SL_WAIT);
        if(relay.phase==SL_RELAY_READY){
            r=sl_remote_control(&remote,now,wire,&n);
            if(r==SL_OK)route(fd,&relay,now,wire,n);else assert(r==SL_WAIT);
        }
        for(unsigned i=0;i<32;i++){
            ssize_t got=recv(fd,outer,sizeof outer,0);
            if(got<0){assert(errno==EAGAIN||errno==EWOULDBLOCK||errno==ECONNREFUSED||errno==EINTR);break;}
            r=sl_relay_receive_encrypted(&relay,now,outer,(size_t)got,wire,&n);
            assert(relay.phase!=SL_RELAY_FAILED);if(r!=SL_OK)continue;
            sl_remote_kind kind=SL_REMOTE_INPUT;
            size_t len;sl_result q=sl_remote_stadium_receive(&remote,now,wire,n,inner,&len,&kind);
            assert(!remote.failed);
            if(q==SL_BAD&&!memcmp(wire,SL_REMOTE_MAGIC,4))forged++;
            if(q==SL_STALE&&!memcmp(wire,SL_REMOTE_MAGIC,4))replayed++;
            if(remote.ready&&!bridge_started){assert(sl_stadium_bridge_init(&bridge,session,role,now)==SL_OK);bridge_started=true;ready_at=now;}
            if(q!=SL_OK)continue;
            if(kind==SL_REMOTE_INPUT){
                sl_input_packet packet;assert(sl_decode_inputs(session,1-role,inner,len,&packet)==SL_OK);
                assert(packet.count==1&&packet.input[0].buttons==(uint16_t)(2-role));menu_received=true;
            }else{
                assert(bridge_started&&sl_stadium_bridge_receive(&bridge,&remote.auth,inner,len,now)!=SL_BAD);received++;
            }
        }
        if(!bridge_started)goto wait;
        if(now>=next_menu&&!local_phase){
            next_menu=now+100;
            sl_input sample={(uint16_t)(role+1),0,0};
            uint8_t raw[SL_UDP_MAX];size_t raw_len=sl_encode(raw,session,role,0,&sample,1);
            assert(raw_len&&sl_remote_input(&remote,now,raw,raw_len,wire,&n)==SL_OK);
            route(fd,&relay,now,wire,n);
        }
        if(menu_received&&!local_phase&&now-ready_at>=500){
            sl_phase phase={session,1,(uint8_t)role};assert(sl_phase_encode(inner,&phase));
            assert(sl_stadium_bridge_local(&bridge,inner,SL_PHASE_SIZE,now)==SL_OK);local_phase=true;
        }
        if(local_phase&&bridge.remote_phase&&decisions<32&&!local_action){
            if(now>=ready_at+800+role*200+decisions*100){
                unsigned decision=decisions+1;uint8_t mask=(uint8_t)(decision%3==0?2:3);
                sl_action action={session,UINT64_C(0x12340000)+decision,decision,(uint8_t)role,mask,SL_ACTION_MOVE,(uint8_t)role};
                if(!(mask&(1u<<role))){action.kind=SL_ACTION_PASS;action.slot=0;}
                else if(mask==2){action.kind=SL_ACTION_SWITCH;action.slot=3;}
                assert(sl_action_encode(inner,&action)&&sl_stadium_bridge_local(&bridge,inner,SL_ACTION_SIZE,now)==SL_OK);
                local_action=true;
            }
        }
        if(decisions==32&&!ended){
            sl_terminal end={session,UINT64_C(0x887766),1,SL_TERMINAL_OUTCOME,(uint8_t)role,2};
            assert(sl_terminal_encode(inner,&end)&&sl_stadium_bridge_local(&bridge,inner,SL_TERMINAL_SIZE,now)==SL_OK);
            end.type=SL_TERMINAL_END;
            assert(sl_terminal_encode(inner,&end)&&sl_stadium_bridge_local(&bridge,inner,SL_TERMINAL_SIZE,now)==SL_OK);ended=true;
        }
        r=sl_stadium_bridge_tick(&bridge,&remote.auth,now,inner,&n);
        if(r==SL_OK)semantic_route(fd,&relay,&remote,now,inner,n);
        else if(r!=SL_WAIT){
            fprintf(stderr,"bridge failed role=%u now=%llu decisions=%u phase=%u peerphase=%u hb=%llu action=%llu/%llu end=%u/%u ACK=%u sent=%u received=%u bad=%u stale=%u\n",role,(unsigned long long)now,decisions,bridge.phase,bridge.remote_phase,(unsigned long long)bridge.last_heartbeat,(unsigned long long)bridge.action_tx,(unsigned long long)bridge.action_rx,bridge.local_end,bridge.remote_end,bridge.end_ack,encrypted,received,forged,replayed);
            abort();
        }
        r=sl_stadium_bridge_delivery(&bridge,inner,&n);
        if(r==SL_OK){
            if(n==SL_ACTION_SIZE&&!memcmp(inner,SL_ACTION_MAGIC,4)){
                sl_action action;assert(sl_action_decode(inner,n,&action)&&action.role==1-role&&action.decision==decisions+1);
                decisions++;local_action=false;
            }else{
                sl_terminal end;assert(sl_terminal_decode(inner,n,&end)&&end.type==SL_TERMINAL_CONFIRM&&end.digest==UINT64_C(0x887766)&&end.role==1-role);
                done=now;
            }
            sl_stadium_bridge_delivered(&bridge);
        }else assert(r==SL_WAIT);
        if(done&&now-done>=1000)break;
wait: {struct timespec pause={0,5000000};nanosleep(&pause,NULL);}
    }
    assert(decisions==32&&done&&menu_received&&dropped&&forged&&replayed&&received&&relay.phase==SL_RELAY_READY);
    printf("role %u: 32 semantic decisions, terminal confirmed, encrypted sends %u, omitted %u, forged %u and replay %u rejected\n",role,encrypted,dropped,forged,replayed);
    sl_remote_clear(&remote);sl_relay_clear(&relay);close(fd);return 0;
}
