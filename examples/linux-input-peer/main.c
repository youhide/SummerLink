/* Original host-side cooperative reference opponent. No USB or serial I/O. */
#define _DEFAULT_SOURCE
#define _POSIX_C_SOURCE 200809L
#include "auth.h"
#include "game.h"
#include "lan.h"
#include "pacing.h"
#include "provision.h"
#include "remote.h"
#include "relay.h"
#include "crypto_gcm_openssl.h"
#ifdef SL_REFERENCE_MBEDTLS
#include "crypto_mbedtls.h"
#include "crypto_gcm_mbedtls.h"
#endif
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <inttypes.h>
#include <net/if.h>
#include <openssl/crypto.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

enum { MAX_TICKS_TEST=120, MAX_RUNTIME_MS=60000, TEST_RUNTIME_MS=15000 };
typedef struct {
    uint32_t local,peer;
    uint16_t local_port,peer_port;
    unsigned role;
    uint64_t session;
    uint8_t key[SL_AUTH_KEY];
} config;
static volatile sig_atomic_t interrupted;
static void stop(int sig) {(void)sig;interrupted=1;}
static bool hmac(const uint8_t key[SL_AUTH_KEY],const uint8_t *data,size_t len,uint8_t tag[SL_AUTH_TAG]){
    unsigned n=0;return HMAC(EVP_sha256(),key,SL_AUTH_KEY,data,len,tag,&n)!=NULL&&n==SL_AUTH_TAG;
}
static bool equal(const uint8_t *a,const uint8_t *b,size_t n){return CRYPTO_memcmp(a,b,n)==0;}
static const sl_crypto crypto={hmac,equal};
static uint64_t micros(void){
    struct timespec t;if(clock_gettime(CLOCK_MONOTONIC,&t)!=0)return 0;
    return (uint64_t)t.tv_sec*1000000+(uint64_t)t.tv_nsec/1000;
}
static bool ip(const char *s,uint32_t *out){
    struct in_addr addr;if(inet_pton(AF_INET,s,&addr)!=1)return false;
    *out=ntohl(addr.s_addr);return true;
}
static bool port(const char *s,uint16_t *out){
    size_t n=strlen(s);if(!n||n>5)return false;
    unsigned v=0;for(size_t i=0;i<n;i++){if(s[i]<'0'||s[i]>'9')return false;v=v*10+(unsigned)(s[i]-'0');}
    if(v<1024||v>65535)return false;
    *out=(uint16_t)v;return true;
}
static int hex(char c){
    if(c>='0'&&c<='9')return c-'0';
    if(c>='a'&&c<='f')return c-'a'+10;
    if(c>='A'&&c<='F')return c-'A'+10;
    return -1;
}
static bool fromhex(const char *s,uint8_t *p,size_t n){
    if(strlen(s)!=2*n)return false;
    for(size_t i=0;i<n;i++){
        int a=hex(s[i*2]),b=hex(s[i*2+1]);if(a<0||b<0)return false;p[i]=(uint8_t)((a<<4)|b);
    }
    return true;
}
static bool read_private_bytes(const char *path,char *buf,size_t capacity,size_t *used){
    int fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0)return false;
    struct stat st;bool ok=false;*used=0;
    if(fstat(fd,&st)!=0||!S_ISREG(st.st_mode)||st.st_uid!=geteuid()||(st.st_mode&077)||
       st.st_size<=0||st.st_size>=(off_t)capacity)goto done;
    while(*used<capacity){
        ssize_t n=read(fd,buf+*used,capacity-*used);
        if(n<0&&errno==EINTR)continue;
        if(n<0)goto done;
        if(!n)break;
        *used+=(size_t)n;
    }
    ok=*used==(size_t)st.st_size&&*used<capacity&&buf[*used-1]=='\n'&&!memchr(buf,0,*used);
done:
    close(fd);return ok;
}
static bool read_config(const char *path,config *c){
    char buf[256]={0};size_t used=0;bool ok=false;
    if(!read_private_bytes(path,buf,sizeof buf,&used))goto done;
    char *field[7];size_t pos=0;
    for(unsigned i=0;i<7;i++){
        field[i]=buf+pos;char *end=memchr(buf+pos,'\n',used-pos);
        if(!end)goto done;
        *end=0;pos=(size_t)(end-buf)+1;
    }
    if(pos!=used||!ip(field[0],&c->local)||!port(field[1],&c->local_port)||
       !ip(field[2],&c->peer)||!port(field[3],&c->peer_port)||
       (strcmp(field[4],"0")&&strcmp(field[4],"1")))goto done;
    c->role=(unsigned)(field[4][0]-'0');
    uint8_t session[8];
    if(!fromhex(field[5],session,sizeof session)||!fromhex(field[6],c->key,sizeof c->key))goto done;
    for(unsigned i=0;i<8;i++)c->session=(c->session<<8)|session[i];
    bool varied=false;for(unsigned i=1;i<sizeof c->key;i++)if(c->key[i]!=c->key[0])varied=true;
    ok=c->session&&varied;
done:
    sl_secure_clear(buf,sizeof buf);if(!ok)sl_secure_clear(c,sizeof *c);return ok;
}
/* SLB2 role material is distinct from the game key and may only name
   the exact connected loopback regional fixture endpoint. */
static bool read_role(const char *path,const config *c,sl_relay *relay,const sl_crypto *provider){
    char buf[256]={0};size_t used=0;bool ok=false;uint8_t role_key[32]={0},challenge[16]={0};
    if(!read_private_bytes(path,buf,sizeof buf,&used))goto done;
    buf[used-1]=0;
    char *f[7]={buf};unsigned count=1;
    for(size_t i=0;i+1<used;i++){
        if(buf[i]==' '){
            if(!i||!buf[i-1]||i+2==used||count==7)goto done;
            buf[i]=0;f[count++]=buf+i+1;
        }else if(buf[i]<32||buf[i]>126)goto done;
    }
    if(count!=7||strcmp(f[0],"SLB2")||strcmp(f[1],"credentials")||
       !sl_relay_room(f[2])||strlen(f[5])!=1||f[5][0]!=(char)('0'+c->role))goto done;
    uint8_t sid[8];uint64_t session=0;
    if(!fromhex(f[3],sid,sizeof sid)||!fromhex(f[6],role_key,sizeof role_key)||!memcmp(role_key,c->key,32))goto done;
    for(unsigned i=0;i<8;i++)session=(session<<8)|sid[i];
    char *colon=strchr(f[4],':');uint32_t addr;uint16_t prt;
    if(!colon||session!=c->session)goto done;
    *colon=0;
    if(!ip(f[4],&addr)||!port(colon+1,&prt)||addr!=c->peer||addr!=0x7f000001u||prt!=c->peer_port)goto done;
    if(RAND_bytes(challenge,sizeof challenge)!=1)goto done;
    ok=sl_relay_init_encrypted(relay,provider,f[2],session,c->role,role_key,challenge,0)==SL_OK;
done:
    sl_secure_clear(role_key,sizeof role_key);sl_secure_clear(challenge,sizeof challenge);sl_secure_clear(buf,sizeof buf);
    return ok;
}
/* Private mode never accepts loopback, wildcard or a peer outside the exact
   assigned station subnet. Loopback is an explicit offline test mode only. */
static bool binding(const config *c,uint32_t *mask){
    struct ifaddrs *list=NULL;if(getifaddrs(&list)!=0)return false;
    unsigned found=0;uint32_t selected=0;
    for(struct ifaddrs *i=list;i;i=i->ifa_next){
        if(!i->ifa_addr||!i->ifa_netmask||i->ifa_addr->sa_family!=AF_INET||
           i->ifa_netmask->sa_family!=AF_INET||!(i->ifa_flags&IFF_UP)||(i->ifa_flags&IFF_LOOPBACK))continue;
        uint32_t local=ntohl(((struct sockaddr_in *)i->ifa_addr)->sin_addr.s_addr);
        uint32_t m=ntohl(((struct sockaddr_in *)i->ifa_netmask)->sin_addr.s_addr);
        if(local==c->local&&sl_local_peer(local,m,c->peer)){found++;selected=m;}
    }
    freeifaddrs(list);if(found!=1)return false;*mask=selected;return true;
}
static bool transient(int e){return e==EAGAIN||e==EWOULDBLOCK||e==EINTR||e==ECONNREFUSED||e==ENOBUFS||e==EHOSTUNREACH||e==ENETUNREACH;}
static bool send_packet(int fd,const uint8_t *wire,size_t n){
    ssize_t sent=send(fd,wire,n,0);return sent==(ssize_t)n||(sent<0&&transient(errno));
}
static bool send_game(int fd,sl_relay *relay,uint64_t now,const uint8_t *wire,size_t n){
    if(!relay)return send_packet(fd,wire,n);
    uint8_t outer[SL_RELAY_MAX];size_t len=0;
    return sl_relay_send_encrypted(relay,now,wire,n,outer,&len)==SL_OK&&send_packet(fd,outer,len);
}
static sl_input sample(unsigned role,uint32_t frame){
    /* Deterministic visible motion on both original demo displays. */
    static const int8_t axis[4][2]={{48,0},{0,48},{-48,0},{0,-48}};
    unsigned phase=(frame/30+role*2)%4;
    return (sl_input){0,axis[phase][0],axis[phase][1]};
}
static int bound(int n,int lo,int hi){return n<lo?lo:n>hi?hi:n;}
static void digest_input(uint64_t *hash,sl_input input){
    uint8_t bytes[4]={(uint8_t)(input.buttons>>8),(uint8_t)input.buttons,(uint8_t)input.x,(uint8_t)input.y};
    for(unsigned i=0;i<4;i++){*hash^=bytes[i];*hash*=UINT64_C(1099511628211);}
}
static bool deliver(sl_game *game,sl_app_sender *app,sl_lan *lan,uint64_t now){
    uint8_t plain[SL_UDP_MAX],ack[SL_APP_HEADER];size_t n=0;const uint8_t *wire;
    sl_result r=sl_lan_next(lan,now,100,plain,&n);
    if(r==SL_WAIT)return true;
    if(r!=SL_OK||sl_app_begin(app,plain,n)!=SL_OK||
       sl_app_send_due(app,now,5000,&wire,&n)!=SL_OK||
       sl_game_remote(game,wire,n,ack)!=SL_OK||sl_app_ack(app,ack,sizeof ack)!=SL_OK)return false;
    sl_lan_sent(lan,now);return true;
}
int main(int argc,char **argv){
    bool regional=argc==4&&!strcmp(argv[1],"--loopback-encrypted-relay-test");
    bool encrypted=regional||(argc==3&&!strcmp(argv[1],"--loopback-encrypted-test"));
    bool fixture=encrypted||(argc==3&&!strcmp(argv[1],"--loopback-test"));
    if((argc!=3&&!regional)||(!fixture&&strcmp(argv[1],"--private-lan"))){
        fputs("Usage: linux-input-peer --private-lan CONFIG | --loopback-test CONFIG | --loopback-encrypted-test CONFIG | --loopback-encrypted-relay-test CONFIG ROLE_FILE\n",stderr);return 1;
    }
    config cfg={0};sl_auth auth={0};sl_remote remote={0};sl_relay relay={0};sl_game game={0};sl_lan lan={0};sl_pacer pace={0};sl_app_sender app={0};
    int fd=-1,code=1,x[2]={80,240},y[2]={120,120};uint32_t mask=0;
    if(!read_config(argv[2],&cfg)){fputs("Invalid private configuration\n",stderr);goto finish;}
    if(fixture){
        if(cfg.local!=0x7f000001u||cfg.peer!=0x7f000001u||cfg.local_port==cfg.peer_port){
            fputs("Loopback test requires distinct local ports on 127.0.0.1\n",stderr);goto finish;
        }
    }else if(!binding(&cfg,&mask)){fputs("No unique reviewed private interface binding\n",stderr);goto finish;}
    const sl_crypto *provider=&crypto;const sl_gcm *gcm=&sl_openssl_gcm;
#ifdef SL_REFERENCE_MBEDTLS
    if(encrypted){provider=&sl_mbedtls_crypto;gcm=&sl_mbedtls_gcm;}
#endif
    if(regional&&!read_role(argv[3],&cfg,&relay,provider)){fputs("Invalid encrypted role configuration\n",stderr);goto finish;}
    fd=socket(AF_INET,SOCK_DGRAM|SOCK_CLOEXEC,0);
    struct sockaddr_in from={.sin_family=AF_INET,.sin_port=htons(cfg.local_port),.sin_addr.s_addr=htonl(cfg.local)};
    struct sockaddr_in to={.sin_family=AF_INET,.sin_port=htons(cfg.peer_port),.sin_addr.s_addr=htonl(cfg.peer)};
    if(fd<0||bind(fd,(struct sockaddr*)&from,sizeof from)!=0||connect(fd,(struct sockaddr*)&to,sizeof to)!=0||
       fcntl(fd,F_SETFL,O_NONBLOCK)!=0){fputs("UDP binding failed\n",stderr);goto finish;}
    uint8_t nonce[SL_AUTH_NONCE];uint64_t start=micros(),last_check=0,next_send=0,next_report=0,done=0;
    if(!start||RAND_bytes(nonce,sizeof nonce)!=1||
       (encrypted?sl_remote_init(&remote,provider,gcm,cfg.session,cfg.role,cfg.key,nonce,0):
        sl_auth_init(&auth,&crypto,cfg.session,cfg.role,cfg.key,nonce,0))!=SL_OK||
       sl_game_init(&game,cfg.session,cfg.role)!=SL_OK||
       sl_pacer_init(&pace,16667,2,0)!=SL_OK){sl_secure_clear(nonce,sizeof nonce);goto finish;}
    sl_secure_clear(nonce,sizeof nonce);sl_secure_clear(cfg.key,sizeof cfg.key);
    sl_app_sender_init(&app,cfg.session);
    signal(SIGINT,stop);signal(SIGTERM,stop);
    bool established=false,checkpoint=false;uint64_t hash=UINT64_C(14695981039346656037);
    while(!interrupted){
        uint64_t clock=micros();if(clock<start)goto finish;
        uint64_t now_us=clock-start,now=now_us/1000;
        if(now>=(fixture?TEST_RUNTIME_MS:MAX_RUNTIME_MS)){fputs("Reference peer deadline reached\n",stderr);goto finish;}
        if(!fixture&&now-last_check>=100){
            last_check=now;uint32_t current;
            if(!binding(&cfg,&current)||current!=mask){fputs("Private interface changed; stopped\n",stderr);goto finish;}
        }
        if(encrypted?sl_remote_expired(&remote,now,5000,5000):sl_auth_expired(&auth,now,fixture?5000:60000,5000))goto finish;
        uint8_t wire[SL_RELAY_MAX+1],plain[SL_UDP_MAX],inner[SL_REMOTE_MAX];size_t n=0;
        sl_result r=SL_WAIT;
        if(regional){
            r=sl_relay_tick(&relay,now,wire,&n);
            if(r==SL_OK){if(!send_packet(fd,wire,n))goto finish;}
            else if(r!=SL_WAIT)goto finish;
        }
        if(!regional||relay.phase==SL_RELAY_READY)
            r=encrypted?sl_remote_control(&remote,now,wire,&n):sl_auth_control(&auth,now,wire,&n);
        else r=SL_WAIT;
        if(r==SL_OK){if(!send_game(fd,regional?&relay:NULL,now,wire,n))goto finish;}
        else if(r!=SL_WAIT)goto finish;
        for(unsigned i=0;i<8;i++){
            ssize_t got=recv(fd,wire,sizeof wire,0);
            if(got<0){if(transient(errno))break;goto finish;}
            if(got==0)continue;
            const uint8_t *received=wire;size_t received_len=(size_t)got;
            if(regional){
                r=sl_relay_receive_encrypted(&relay,now,wire,(size_t)got,inner,&received_len);
                if(relay.phase==SL_RELAY_FAILED)goto finish;
                if(r!=SL_OK)continue;
                received=inner;
            }else if(got>(encrypted?SL_REMOTE_MAX:SL_AUTH_MAX))continue;
            r=encrypted?sl_remote_receive(&remote,now,received,received_len,plain,&n):sl_auth_receive(&auth,now,received,received_len,plain,&n);
            if(encrypted?remote.failed:auth.failed)goto finish;
            if((encrypted?remote.ready:auth.established)&&!established){
                if(sl_lan_init(&lan,cfg.session,cfg.role,now)!=SL_OK)goto finish;
                established=true;
                if(!fixture)puts("Authenticated reference peer; scripted inputs active");
            }
            if(r==SL_OK){
                if(!established)goto finish;
                r=sl_lan_receive(&lan,plain,n,now);
                if(r==SL_CONFLICT||lan.failed)goto finish;
            }
        }
        if(established){
            if(sl_lan_expired(&lan,now,15000))goto finish;
            if(!deliver(&game,&app,&lan,now))goto finish;
            if(sl_pacer_sample_due(&pace,now_us)){
                uint32_t frame=game.has_input?game.captured+1:0;
                r=sl_game_capture_next(&game,sample(cfg.role,frame));
                if(r!=SL_OK&&r!=SL_WAIT)goto finish;
            }
            if(now>=next_send){
                next_send=now+8;n=sl_game_inputs(&game,plain);
                if(n){size_t sealed=0;if((encrypted?sl_remote_input(&remote,now,plain,n,wire,&sealed):sl_auth_input(&auth,now,plain,n,wire,&sealed))!=SL_OK||!send_game(fd,regional?&relay:NULL,now,wire,sealed))goto finish;}
            }
            sl_input pair[2];r=sl_pacer_tick(&pace,&game,now_us,pair);
            if(r==SL_OK){
                for(unsigned p=0;p<2;p++){
                    x[p]=bound(x[p]+pair[p].x/16,17,302);y[p]=bound(y[p]-pair[p].y/16,86,206);
                    digest_input(&hash,pair[p]);
                }
                if(fixture&&!checkpoint&&game.lockstep.next==MAX_TICKS_TEST){
                    checkpoint=true;done=now;
                    printf("tick %u digest %016" PRIx64 " P1 %d,%d P2 %d,%d\n",MAX_TICKS_TEST,hash,x[0],y[0],x[1],y[1]);
                    fflush(stdout);
                }
            }else if(r!=SL_WAIT)goto finish;
            if(pace.failed)goto finish;
            if(!fixture&&now>=next_report){
                next_report=now+1000;
                printf("tick %" PRIu32 " P1 %d,%d P2 %d,%d%s\n",game.lockstep.next,x[0],y[0],x[1],y[1],r==SL_WAIT?" waiting":"");
                fflush(stdout);
            }
            if(checkpoint&&now-done>=1000){code=0;goto finish;}
        }
        struct timespec delay={.tv_sec=0,.tv_nsec=1000000};nanosleep(&delay,NULL);
    }
    if(!fixture&&established)code=0;
finish:
    if(fd>=0)close(fd);
    sl_auth_clear(&auth);sl_remote_clear(&remote);sl_relay_clear(&relay);sl_secure_clear(&cfg,sizeof cfg);sl_secure_clear(&game,sizeof game);
    sl_secure_clear(&lan,sizeof lan);sl_secure_clear(&app,sizeof app);
    if(code)fputs("Reference peer stopped without completing its session\n",stderr);
    return code;
}
