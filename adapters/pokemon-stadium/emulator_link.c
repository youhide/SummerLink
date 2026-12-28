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
    memset(s,0,sizeof *s);s->fd=-1;s->role=role;s->action_next=1;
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
/* SLT1 is an explicit emulator-fixture terminal domain, separate from
 * ordinary SLN3 input and its replay sequence. No legacy/firmware support is
 * inferred. An authenticated peer can only enter this domain after the game
 * has independently observed the same terminal outcome. */
enum { END_BODY=68,END_SIZE=100,END_MAX_SKEW=8 };
static void put_be(uint8_t *p,uint64_t x,unsigned n){
    for(unsigned i=0;i<n;i++)p[i]=(uint8_t)(x>>(8*(n-1-i)));
}
static uint64_t get_be(const uint8_t *p,unsigned n){
    uint64_t x=0;for(unsigned i=0;i<n;i++)x=x<<8|p[i];return x;
}
static bool terminal_match(sl_emulator_link *s){
    if(!s->outcome_ready||!s->remote_end)return true;
    if(s->winner!=s->remote_winner||s->outcome!=s->remote_outcome){
        s->terminal_failed=true;return false;
    }
    return true;
}
bool sl_emulator_link_mark_outcome(sl_emulator_link *s,unsigned winner,uint64_t digest){
    if(winner<1||winner>2||!digest||s->terminal_failed)return false;
    if(s->outcome_ready&&(s->winner!=winner||s->outcome!=digest))return false;
    s->winner=winner;s->outcome=digest;s->outcome_ready=true;
    return terminal_match(s);
}
static bool send_end(sl_emulator_link *s){
    if(!s->local_end||!s->outcome_ready||!s->auth.established||s->end_tx==UINT64_MAX)return false;
    uint8_t p[END_SIZE]={0};
    memcpy(p,"SLT1",4);p[4]=(uint8_t)s->role;p[5]=(uint8_t)s->remote_end;p[6]=(uint8_t)s->winner;
    put_be(p+8,s->auth.session,8);put_be(p+16,++s->end_tx,8);
    put_be(p+24,s->end_frame,4);put_be(p+28,s->outcome,8);
    memcpy(p+36,s->auth.nonce,16);memcpy(p+52,s->auth.peer,16);
    if(!s->auth.crypto.hmac(s->auth.key,p,END_BODY,p+END_BODY))return false;
    if(++s->terminal_sent%3==0){s->terminal_dropped++;return true;}
    return emit(s,p,sizeof p,false);
}
static bool receive_end(sl_emulator_link *s,const uint8_t *p,size_t n){
    if(n!=END_SIZE||!s->auth.established||p[4]!=1-s->role||p[5]>1||p[6]<1||p[6]>2||p[7]||
       get_be(p+8,8)!=s->auth.session||memcmp(p+36,s->auth.peer,16)||memcmp(p+52,s->auth.nonce,16))return true;
    uint8_t tag[32];
    if(!s->auth.crypto.hmac(s->auth.key,p,END_BODY,tag))return false;
    bool valid=s->auth.crypto.equal(tag,p+END_BODY,32);
    sl_secure_clear(tag,sizeof tag);
    if(!valid)return true;
    uint64_t sequence=get_be(p+16,8),digest=get_be(p+28,8);
    uint32_t frame=(uint32_t)get_be(p+24,4);
    if(!sequence||sequence<=s->end_rx)return true;
    if(!digest||!frame)return false;
    if(s->remote_end&&(frame!=s->remote_end_frame||digest!=s->remote_outcome||p[6]!=s->remote_winner))return false;
    uint32_t local=s->lockstep.next,distance=frame>local?frame-local:local-frame;
    if(distance>END_MAX_SKEW)return false;
    s->end_rx=sequence;s->remote_end=true;s->remote_end_frame=frame;s->remote_outcome=digest;s->remote_winner=p[6];
    if(p[5]){if(!s->local_end)return false;s->remote_ack=true;}
    return terminal_match(s);
}
/* Distinct authenticated action domain for the retail emulator fixture.
 * The same session nonces bind both directions; an action is identified by
 * its sequence, decision, role, canonical pre-state digest and mask. */
enum { ACTION_BODY=84,ACTION_PACKET=116 };
static bool action_match(sl_emulator_link *s){
    if(!s->action_active||!s->action_have)return true;
    if(s->action_local.decision!=s->action_remote.decision||
       s->action_local.digest!=s->action_remote.digest||
       s->action_local.mask!=s->action_remote.mask){s->action_failed=true;return false;}
    return true;
}
static bool send_action(sl_emulator_link *s){
    if(!s->action_active||!s->auth.established||s->action_tx==UINT64_MAX)return false;
    uint8_t p[ACTION_PACKET]={0};
    memcpy(p,"SAX1",4);p[4]=(uint8_t)s->role;p[5]=(uint8_t)s->action_have;
    put_be(p+8,s->auth.session,8);put_be(p+16,++s->action_tx,8);
    memcpy(p+24,s->auth.nonce,16);memcpy(p+40,s->auth.peer,16);
    if(!sl_action_encode(p+56,&s->action_local)||
       !s->auth.crypto.hmac(s->auth.key,p,ACTION_BODY,p+ACTION_BODY))return false;
    if(++s->action_sent%5==0){s->action_dropped++;return true;}
    return emit(s,p,sizeof p,false);
}
static bool receive_action(sl_emulator_link *s,const uint8_t *p,size_t n){
    if(n!=ACTION_PACKET||!s->auth.established||p[4]!=1-s->role||p[5]>1||p[6]||p[7]||
       get_be(p+8,8)!=s->auth.session||memcmp(p+24,s->auth.peer,16)||memcmp(p+40,s->auth.nonce,16))return true;
    uint8_t tag[32];
    if(!s->auth.crypto.hmac(s->auth.key,p,ACTION_BODY,tag))return false;
    bool valid=s->auth.crypto.equal(tag,p+ACTION_BODY,32);sl_secure_clear(tag,sizeof tag);
    if(!valid)return true;
    uint64_t seq=get_be(p+16,8);
    if(!seq||seq<=s->action_rx)return true;
    sl_action a;
    if(!sl_action_decode(p+56,SL_ACTION_SIZE,&a)||a.role!=1-s->role||a.session!=s->auth.session)return false;
    if(a.decision<s->action_next)return true;
    if(a.decision!=s->action_next){
        /* One already-authenticated next decision can arrive while the
           current ACK is lingering. It cannot overwrite a current action. */
        if(!s->action_active||!s->action_have||a.decision!=s->action_next+1||p[5])return false;
        if(s->action_future_have&&!sl_action_same(&a,&s->action_future))return false;
        if(seq>s->action_future_seq){s->action_future=a;s->action_future_seq=seq;s->action_future_have=true;}
        s->action_ack=true;
        return true;
    }
    if(s->action_have&&!sl_action_same(&a,&s->action_remote))return false;
    s->action_rx=seq;s->action_remote=a;s->action_have=true;
    if(p[5]){if(!s->action_active)return false;s->action_ack=true;}
    return action_match(s);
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
        if(s->bridge_active&&n>=4&&(!memcmp(wire,"SLH1",4)||!memcmp(wire,"SAX1",4)||!memcmp(wire,"SLT1",4))){
            if(sl_stadium_bridge_receive(&s->bridge,&s->auth,wire,(size_t)n,now)==SL_BAD)return false;
            continue;
        }
        if(n>=4&&!memcmp(wire,"SAX1",4)){if(!receive_action(s,wire,(size_t)n))return false;continue;}
        if(n>=4&&!memcmp(wire,"SLT1",4)){if(!receive_end(s,wire,(size_t)n))return false;continue;}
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
        if(s->remote_end&&s->outcome_ready&&frame>=s->remote_end_frame){
            /* A matched, authenticated terminal declaration describes
               released controls only after the remote game has ended.
               This cannot supply gameplay input or extend the fixed bound. */
            if(!terminal_match(s)||frame-s->remote_end_frame>=END_MAX_SKEW)return false;
            sl_result added=sl_put(&s->lockstep,1-s->role,frame,(sl_input){0,0,0});
            if(added!=SL_OK)return false;
            s->terminal_fill++;
        }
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
bool sl_emulator_link_bridge_phase(sl_emulator_link *s,const uint8_t *p,size_t n){
    uint64_t now=time_ms();
    if(s->bridge_active||now==UINT64_MAX||!s->auth.established||
       sl_stadium_bridge_init(&s->bridge,s->auth.session,s->role,now)!=SL_OK||
       sl_stadium_bridge_local(&s->bridge,p,n,now)!=SL_OK)return false;
    s->bridge_active=true;return true;
}
bool sl_emulator_link_bridge_idle(sl_emulator_link *s){
    if(!s->bridge_active)return true;
    uint64_t now=time_ms();uint8_t wire[SL_STADIUM_WIRE_MAX];size_t n;
    if(now==UINT64_MAX||!pump(s,s->lockstep.next,now,false))return false;
    sl_result r=sl_stadium_bridge_tick(&s->bridge,&s->auth,now,wire,&n);
    if(r==SL_WAIT)return true;
    if(r!=SL_OK)return false;
    if(!memcmp(wire,"SAX1",4)){if(++s->action_sent%5==0){s->action_dropped++;return true;}}
    if(!memcmp(wire,"SLT1",4)){if(++s->terminal_sent%3==0){s->terminal_dropped++;return true;}}
    return emit(s,wire,n,false);
}
bool sl_emulator_link_bridge_local(sl_emulator_link *s,const uint8_t *p,size_t n,uint8_t *out,size_t *len){
    *len=0;uint64_t start=time_ms();
    if(!s->bridge_active||start==UINT64_MAX||sl_stadium_bridge_local(&s->bridge,p,n,start)!=SL_OK)return false;
    if(n==SL_TERMINAL_SIZE&&!memcmp(p,SL_TERMINAL_MAGIC,4)&&p[4]==SL_TERMINAL_OUTCOME)return true;
    for(;;){
        uint64_t now=time_ms();
        if(now==UINT64_MAX||now<start||now-start>=15000||!sl_emulator_link_bridge_idle(s))return false;
        sl_result r=sl_stadium_bridge_delivery(&s->bridge,out,len);
        if(r==SL_OK){
            sl_stadium_bridge_delivered(&s->bridge);
            if(!memcmp(out,SL_TERMINAL_MAGIC,4)){
                s->end_frame=s->remote_end_frame=s->bridge.frontier;
                /* Keep sending authenticated terminal acknowledgements while
                   the other process consumes its own confirmation. */
                uint64_t until=time_ms()+1000;
                while(time_ms()<until){
                    if(!sl_emulator_link_bridge_idle(s))return false;
                    struct pollfd fd={.fd=s->fd,.events=POLLIN};if(poll(&fd,1,5)<0&&errno!=EINTR)return false;
                }
            }
            return true;
        }
        if(r!=SL_WAIT)return false;
        struct pollfd fd={.fd=s->fd,.events=POLLIN};if(poll(&fd,1,5)<0&&errno!=EINTR)return false;
    }
}
bool sl_emulator_link_action(sl_emulator_link *s,const sl_action *local,sl_action *remote){
    if(!remote||!s->auth.established||s->action_active||s->action_failed||
       !sl_action_valid(local)||local->session!=s->auth.session||local->role!=s->role||
       local->decision!=s->action_next)return false;
    s->action_active=true;s->action_local=*local;
    if(!action_match(s))return false;
    uint64_t start=time_ms(),next=start,linger=0;
    if(start==UINT64_MAX)return false;
    for(;;){
        uint64_t now=time_ms();
        if(now==UINT64_MAX||now<start||now-start>=15000)return false;
        if(!pump(s,s->lockstep.next,now,false))return false;
        if(now>=next){if(!send_action(s))return false;next=now+20;}
        if(s->action_have&&s->action_ack&&action_match(s)){
            if(!linger)linger=now+150;
            if(now>=linger){
                *remote=s->action_remote;s->action_next++;
                s->action_active=s->action_have=s->action_ack=false;
                if(s->action_future_have){
                    s->action_remote=s->action_future;s->action_have=true;
                    if(s->action_future_seq>s->action_rx)s->action_rx=s->action_future_seq;
                    s->action_future_have=false;s->action_future_seq=0;
                }
                return true;
            }
        }
        struct pollfd p={.fd=s->fd,.events=POLLIN};
        if(poll(&p,1,5)<0&&errno!=EINTR)return false;
    }
}
bool sl_emulator_link_finish(sl_emulator_link *s){
    if(!s->outcome_ready||s->local_end||!s->auth.established)return false;
    s->local_end=true;s->end_frame=s->lockstep.next;
    uint64_t start=time_ms(),next=start,linger=0;
    if(start==UINT64_MAX)return false;
    for(;;){
        uint64_t now=time_ms();
        if(now==UINT64_MAX||now<start||now-start>=5000)return false;
        if(!pump(s,s->end_frame,now,false))return false;
        if(now>=next){if(!send_end(s))return false;next=now+20;}
        if(s->remote_end&&s->remote_ack&&terminal_match(s)){
            if(!linger)linger=now+250;
            if(now>=linger)return true;
        }
        struct pollfd p={.fd=s->fd,.events=POLLIN};
        if(poll(&p,1,5)<0&&errno!=EINTR)return false;
    }
}
void sl_emulator_link_close(sl_emulator_link *s) {
    if(s->fd>=0)close(s->fd);
    s->fd=-1;sl_auth_clear(&s->auth);
}
