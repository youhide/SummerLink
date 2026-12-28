#define _POSIX_C_SOURCE 200809L
#include "emulator_link.h"
#include "crypto_openssl.h"
#include "provision.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <openssl/rand.h>
#include <poll.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static uint64_t time_ms(void) {
    struct timespec t;
    if(clock_gettime(CLOCK_MONOTONIC,&t)!=0)return UINT64_MAX;
    return (uint64_t)t.tv_sec*1000u+(uint64_t)t.tv_nsec/1000000u;
}
static bool load_key(const char *path,uint8_t out[40]) {
    int fd=open(path,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
    if(fd<0)return false;
    struct stat st;bool good=fstat(fd,&st)==0 && S_ISREG(st.st_mode) &&
      st.st_uid==getuid() && (st.st_mode&0777)==0600 && st.st_size==40;
    size_t n=0;
    while(good && n<40){
        ssize_t r=read(fd,out+n,40-n);
        if(r<0&&errno==EINTR)continue;
        if(r<=0){good=false;break;}
        n+=(size_t)r;
    }
    close(fd);return good;
}
bool sl_emulator_link_open(sl_emulator_link *s,unsigned role,unsigned local_port,
                           unsigned peer_port,const char *key_file) {
    memset(s,0,sizeof *s);s->fd=-1;s->role=role;
    if(role>1 || local_port<1024 || local_port>65535 || peer_port<1024 ||
       peer_port>65535 || local_port==peer_port)return false;
    uint8_t file[40]={0},nonce[SL_AUTH_NONCE];
    bool ok=load_key(key_file,file)&&RAND_bytes(nonce,sizeof nonce)==1;
    uint64_t session=0;
    for(unsigned i=0;i<8;i++)session=(session<<8)|file[i];
    uint64_t now=time_ms();
    if(ok && now!=UINT64_MAX)ok=sl_auth_init(&s->auth,&sl_test_openssl,session,role,file+8,nonce,now)==SL_OK;
    sl_secure_clear(file,sizeof file);sl_secure_clear(nonce,sizeof nonce);
    if(!ok)return false;
    sl_lockstep_init(&s->lockstep,session);
    struct sockaddr_in a={.sin_family=AF_INET,.sin_port=htons((uint16_t)local_port),.sin_addr={htonl(INADDR_LOOPBACK)}};
    s->fd=socket(AF_INET,SOCK_DGRAM|SOCK_NONBLOCK|SOCK_CLOEXEC,0);
    if(s->fd<0)goto fail;
    if(bind(s->fd,(struct sockaddr*)&a,sizeof a)<0)goto fail;
    a.sin_port=htons((uint16_t)peer_port);
    if(connect(s->fd,(struct sockaddr*)&a,sizeof a)<0)goto fail;
    return true;
fail:
    sl_emulator_link_close(s);return false;
}
static bool emit(sl_emulator_link *s,const uint8_t *p,size_t n,bool data) {
    if(data && ++s->attempted%17==0){s->dropped++;return true;}
    ssize_t r=send(s->fd,p,n,0);
    return r==(ssize_t)n || (r<0&&(errno==EAGAIN||errno==EINTR||errno==ECONNREFUSED));
}
static bool offer(sl_emulator_link *s,uint32_t frame,uint64_t now) {
    uint8_t body[SL_UDP_MAX],wire[SL_AUTH_MAX];size_t len;
    unsigned n=frame<SL_WINDOW-1?frame+1:SL_WINDOW;
    uint32_t first=frame+1-n;sl_input ordered[SL_WINDOW];
    for(unsigned i=0;i<n;i++)ordered[i]=s->history[(first+i)%SL_WINDOW];
    size_t body_len=sl_encode_progress(body,s->lockstep.session,s->role,first,s->lockstep.next,ordered,n);
    if(!body_len)return false;
    sl_result r=sl_auth_input(&s->auth,now,body,body_len,wire,&len);
    return r==SL_WAIT || (r==SL_OK&&emit(s,wire,len,true));
}
static bool pump(sl_emulator_link *s,uint32_t frame,uint64_t now,bool send_input) {
    uint8_t wire[SL_AUTH_MAX+1],plain[SL_UDP_MAX];size_t len;
    sl_result r=sl_auth_control(&s->auth,now,wire,&len);
    if(r!=SL_WAIT && (r!=SL_OK || !emit(s,wire,len,false)))return false;
    if(send_input && !offer(s,frame,now))return false;
    for(unsigned i=0;i<32;i++){
        ssize_t n=recv(s->fd,wire,sizeof wire,0);
        if(n<0){
            if(errno==EAGAIN||errno==ECONNREFUSED)return true;
            if(errno==EINTR)continue;
            return false;
        }
        r=sl_auth_receive(&s->auth,now,wire,(size_t)n,plain,&len);
        if(s->auth.failed)return false;
        if(r==SL_OK){s->received++;if(sl_receive(&s->lockstep,1-s->role,plain,len)!=SL_OK)return false;}
    }
    return true;
}
bool sl_emulator_link_exchange(sl_emulator_link *s,uint32_t local,uint32_t pair[2]) {
    if(s->fd<0 || s->lockstep.failed)return false;
    uint32_t frame=s->lockstep.next;
    sl_input input={(uint16_t)(local>>16),(int8_t)(local>>8),(int8_t)local};
    if(sl_put(&s->lockstep,s->role,frame,input)!=SL_OK)return false;
    s->history[frame%SL_WINDOW]=input;
    uint64_t start=time_ms(),next_send=start;
    if(start==UINT64_MAX)return false;
    unsigned deadline=s->auth.established?5000:15000;
    for(;;){
        uint64_t now=time_ms();
        if(now==UINT64_MAX||now<start||now-start>=deadline)return false;
        bool sending=now>=next_send;
        if(!pump(s,frame,now,sending))return false;
        if(sending)next_send=now+5;
        sl_input confirmed[2];
        sl_result r=sl_take(&s->lockstep,confirmed);
        if(r==SL_OK){
            for(unsigned i=0;i<2;i++)pair[i]=(uint32_t)confirmed[i].buttons<<16 |
                                      (uint32_t)(uint8_t)confirmed[i].x<<8 | (uint8_t)confirmed[i].y;
            s->exchanged++;
            /* Retained window plus cumulative progress is sent again at the
               next poll. This final offer also acknowledges current progress. */
            return offer(s,frame,now);
        }
        if(r!=SL_WAIT)return false;
        struct pollfd p={.fd=s->fd,.events=POLLIN};
        if(poll(&p,1,5)<0&&errno!=EINTR)return false;
    }
}
void sl_emulator_link_close(sl_emulator_link *s) {
    if(s->fd>=0)close(s->fd);
    s->fd=-1;sl_auth_clear(&s->auth);
}
