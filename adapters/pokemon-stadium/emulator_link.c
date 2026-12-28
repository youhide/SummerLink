#define _POSIX_C_SOURCE 200809L
#include "emulator_link.h"
#include "crypto_openssl.h"
#include "crypto_gcm_openssl.h"
#include <stdio.h>
#include <stdlib.h>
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
static bool lowercase_hex(const char *p,size_t n){
    for(size_t i=0;i<n;i++)if(!((p[i]>='0'&&p[i]<='9')||(p[i]>='a'&&p[i]<='f')))return false;
    return true;
}
static bool load_role(const char *path,unsigned role,uint64_t session,unsigned port,char room[17],uint8_t key[32]){
    int fd=open(path,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
    if(fd<0)return false;
    struct stat st;char line[257]={0};bool ok=fstat(fd,&st)==0&&S_ISREG(st.st_mode)&&
        st.st_uid==getuid()&&(st.st_mode&0777)==0600&&st.st_size>0&&st.st_size<=256;
    size_t n=0;
    while(ok&&n<(size_t)st.st_size){
        ssize_t got=read(fd,line+n,(size_t)st.st_size-n);
        if(got<0&&errno==EINTR)continue;
        if(got<=0){ok=false;break;}n+=(size_t)got;
    }
    close(fd);char tag[7],kind[16],sid[17],endpoint[32],hex[65],extra;unsigned owner;
    if(ok)ok=sscanf(line,"%6s %15s %16s %16s %31s %u %64s %c",tag,kind,room,sid,endpoint,&owner,hex,&extra)==7;
    char expected[32];snprintf(expected,sizeof expected,"127.0.0.1:%u",port);
    if(ok)ok=!strcmp(tag,"SLB3")&&!strcmp(kind,"credentials")&&owner==role&&strlen(sid)==16&&lowercase_hex(sid,16)&&
        strtoull(sid,NULL,16)==session&&!strcmp(endpoint,expected)&&strlen(hex)==64&&lowercase_hex(hex,64);
    for(unsigned i=0;ok&&i<32;i++){
        unsigned value;
        if(sscanf(hex+2*i,"%2x",&value)!=1){ok=false;break;}key[i]=(uint8_t)value;
    }
    sl_secure_clear(line,sizeof line);sl_secure_clear(hex,sizeof hex);return ok;
}
static sl_auth *active_auth(sl_emulator_link *s){return s->encrypted_region?&s->remote.auth:&s->auth;}
static bool open_mode(sl_emulator_link *s,unsigned role,unsigned local_port,unsigned peer_port,const char *key_file,const char *role_file){
    memset(s,0,sizeof *s);s->fd=-1;s->role=role;s->action_next=1;s->encrypted_region=role_file!=NULL;
    if(role>1||local_port<1024||local_port>65535||peer_port<1024||peer_port>65535||local_port==peer_port)return false;
    uint8_t file[40]={0},nonce[SL_AUTH_NONCE];
    bool ok=load_key(key_file,file)&&RAND_bytes(nonce,sizeof nonce)==1;
    uint64_t session=0;
    for(unsigned i=0;i<8;i++)session=(session<<8)|file[i];
    uint64_t now=time_ms();
    if(ok&&now!=UINT64_MAX){
        if(role_file){
            uint8_t key[32]={0},relay_nonce[16];char room[17]={0};
            ok=load_role(role_file,role,session,peer_port,room,key)&&memcmp(key,file+8,32)&&
               RAND_bytes(relay_nonce,sizeof relay_nonce)==1&&
               sl_remote_init_stadium(&s->remote,&sl_test_openssl,&sl_openssl_gcm,session,role,file+8,nonce,now)==SL_OK&&
               sl_relay_init_stadium_encrypted(&s->relay,&sl_test_openssl,room,session,role,key,relay_nonce,now)==SL_OK;
            sl_secure_clear(key,sizeof key);sl_secure_clear(relay_nonce,sizeof relay_nonce);
        }else ok=sl_auth_init(&s->auth,&sl_test_openssl,session,role,file+8,nonce,now)==SL_OK;
    }else ok=false;
    sl_secure_clear(file,sizeof file);sl_secure_clear(nonce,sizeof nonce);
    if(!ok){sl_emulator_link_close(s);return false;}
    sl_lockstep_init(&s->lockstep,session);
    if(sl_stadium_bridge_init(&s->bridge,session,role,now)!=SL_OK)goto fail;
    struct sockaddr_in a={.sin_family=AF_INET,.sin_port=htons((uint16_t)local_port),.sin_addr={htonl(INADDR_LOOPBACK)}};
    s->fd=socket(AF_INET,SOCK_DGRAM|SOCK_NONBLOCK|SOCK_CLOEXEC,0);
    if(s->fd<0||bind(s->fd,(struct sockaddr*)&a,sizeof a)<0)goto fail;
    a.sin_port=htons((uint16_t)peer_port);
    if(connect(s->fd,(struct sockaddr*)&a,sizeof a)<0)goto fail;
    return true;
fail:
    sl_emulator_link_close(s);return false;
}
bool sl_emulator_link_open(sl_emulator_link *s,unsigned role,unsigned local_port,unsigned peer_port,const char *key_file){
    return open_mode(s,role,local_port,peer_port,key_file,NULL);
}
bool sl_emulator_link_open_stadium_relay(sl_emulator_link *s,unsigned role,unsigned local_port,unsigned peer_port,const char *key_file,const char *role_file){
    return role_file&&open_mode(s,role,local_port,peer_port,key_file,role_file);
}
static bool send_wire(sl_emulator_link *s,const uint8_t *p,size_t n){
    ssize_t r=send(s->fd,p,n,0);
    return r==(ssize_t)n||(r<0&&(errno==EAGAIN||errno==EINTR||errno==ECONNREFUSED));
}
static bool emit_at(sl_emulator_link *s,const uint8_t *p,size_t n,bool data,uint64_t now) {
    if(data&&++s->attempted%17==0){s->dropped++;return true;}
    if(s->encrypted_region){
        uint8_t outer[SL_RELAY_MAX];size_t len;
        sl_result r=sl_relay_send_encrypted(&s->relay,now,p,n,outer,&len);
        return r==SL_WAIT||(r==SL_OK&&send_wire(s,outer,len));
    }
    return send_wire(s,p,n);
}
static bool emit(sl_emulator_link *s,const uint8_t *p,size_t n,bool data){
    return emit_at(s,p,n,data,time_ms());
}
static bool offer(sl_emulator_link *s,uint32_t frame,uint64_t now) {
    uint8_t body[SL_UDP_MAX],wire[SL_REMOTE_MAX];size_t len;
    unsigned n=frame<SL_WINDOW-1?frame+1:SL_WINDOW;
    uint32_t first=frame+1-n;sl_input ordered[SL_WINDOW];
    for(unsigned i=0;i<n;i++)ordered[i]=s->history[(first+i)%SL_WINDOW];
    size_t body_len=sl_encode_progress(body,s->lockstep.session,s->role,first,s->lockstep.next,ordered,n);
    if(!body_len||sl_stadium_bridge_remember_menu(&s->bridge,body,body_len)==SL_BAD)return false;
#ifdef SL_PHASE_RACE_TEST
    if(s->suppress_menu&&frame==s->suppress_menu_frame)return true;
#endif
    if(s->encrypted_region&&now<s->next_region_input)return true;
    sl_result r=s->encrypted_region?sl_remote_input(&s->remote,now,body,body_len,wire,&len):sl_auth_input(&s->auth,now,body,body_len,wire,&len);
    if(s->encrypted_region&&r==SL_OK)s->next_region_input=now+12;
    return r==SL_WAIT || (r==SL_OK&&emit_at(s,wire,len,true,now));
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
    uint8_t wire[SL_RELAY_MAX+1],plain[SL_STADIUM_WIRE_MAX];size_t len;
    sl_result r;
    if(s->encrypted_region){
        r=sl_relay_tick(&s->relay,now,wire,&len);
        if(r!=SL_WAIT&&(r!=SL_OK||!send_wire(s,wire,len)))return false;
        if(s->relay.phase==SL_RELAY_READY){
            r=sl_remote_control(&s->remote,now,wire,&len);
            if(r!=SL_WAIT&&(r!=SL_OK||!emit_at(s,wire,len,false,now)))return false;
        }
    }else{
        r=sl_auth_control(&s->auth,now,wire,&len);
        if(r!=SL_WAIT&&(r!=SL_OK||!emit_at(s,wire,len,false,now)))return false;
    }
    if(send_input&&!offer(s,frame,now))return false;
    for(unsigned i=0;i<32;i++){
        ssize_t n=recv(s->fd,wire,sizeof wire,0);
        if(n<0){
            if(errno==EAGAIN||errno==ECONNREFUSED)return true;
            if(errno==EINTR)continue;
            return false;
        }
        if(s->encrypted_region){
            uint8_t inner[SL_REMOTE_MAX];size_t size;
            r=sl_relay_receive_encrypted(&s->relay,now,wire,(size_t)n,inner,&size);
            if(s->relay.phase==SL_RELAY_FAILED)return false;
            if(r!=SL_OK)continue;
            sl_remote_kind kind=SL_REMOTE_INPUT;
            r=sl_remote_stadium_receive(&s->remote,now,inner,size,plain,&len,&kind);
            if(s->remote.failed)return false;
            if(r!=SL_OK)continue;
            if(kind==SL_REMOTE_SEMANTIC){
                if(sl_stadium_bridge_receive(&s->bridge,active_auth(s),plain,len,now)==SL_BAD)return false;
                continue;
            }
            if(s->bridge_active)continue; /* no raw menu fallback */
        }else{
            if(n>=4&&(!memcmp(wire,"SLH1",4)||!memcmp(wire,"SLT2",4)||(s->bridge_active&&(!memcmp(wire,"SAX1",4)||!memcmp(wire,"SLT1",4))))){
                if(sl_stadium_bridge_receive(&s->bridge,&s->auth,wire,(size_t)n,now)==SL_BAD)return false;
                continue;
            }
            if(n>=4&&!memcmp(wire,"SAX1",4)){if(!receive_action(s,wire,(size_t)n))return false;continue;}
            if(n>=4&&!memcmp(wire,"SLT1",4)){if(!receive_end(s,wire,(size_t)n))return false;continue;}
            r=sl_auth_receive(&s->auth,now,wire,(size_t)n,plain,&len);
            if(s->auth.failed)return false;
            if(s->bridge_active)continue;
        }
        if(r==SL_OK){s->received++;if(sl_receive(&s->lockstep,1-s->role,plain,len)!=SL_OK)return false;}
    }
    return true;
}
bool sl_emulator_link_exchange(sl_emulator_link *s,uint32_t local,uint32_t pair[2]) {
    if(s->fd<0 || s->lockstep.failed||s->bridge_active)return false;
    uint32_t frame=s->lockstep.next;
    sl_input input={(uint16_t)(local>>16),(int8_t)(local>>8),(int8_t)local};
    if(sl_put(&s->lockstep,s->role,frame,input)!=SL_OK)return false;
    s->history[frame%SL_WINDOW]=input;
    uint64_t start=time_ms(),next_send=start;
    if(start==UINT64_MAX)return false;
    unsigned deadline=active_auth(s)->established?5000:15000;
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
    if(s->bridge_active||now==UINT64_MAX||!active_auth(s)->established||
       sl_stadium_bridge_local(&s->bridge,p,n,now)!=SL_OK||
       sl_stadium_bridge_freeze_menu(&s->bridge)!=SL_OK)return false;
    s->bridge_active=true;return true;
}
bool sl_emulator_link_bridge_idle(sl_emulator_link *s){
    if(!s->bridge_active)return true;
    uint64_t now=time_ms();uint8_t wire[SL_STADIUM_WIRE_MAX];size_t n;
    if(now==UINT64_MAX||!pump(s,s->lockstep.next,now,false))return false;
    /* Finish the old authenticated raw frontier, without advancing it. */
    uint8_t tail[SL_UDP_MAX],sealed[SL_REMOTE_MAX];size_t tail_len,sealed_len;
    sl_result r=sl_stadium_bridge_menu_retry(&s->bridge,now,tail,&tail_len);
    if(r==SL_OK){
        r=s->encrypted_region?sl_remote_input(&s->remote,now,tail,tail_len,sealed,&sealed_len):
          sl_auth_input(&s->auth,now,tail,tail_len,sealed,&sealed_len);
        if(r!=SL_OK)return false;
        s->menu_retries++;
#ifdef SL_PHASE_RACE_TEST
        if(s->suppress_tail_count)s->suppress_tail_count--;
        else
#endif
        if(!emit_at(s,sealed,sealed_len,true,now))return false;
    }else if(r!=SL_WAIT)return false;
    r=sl_stadium_bridge_tick(&s->bridge,active_auth(s),now,wire,&n);
    if(r==SL_WAIT)return true;
    if(r!=SL_OK)return false;
    if(!memcmp(wire,"SAX1",4)){if(++s->action_sent%5==0){s->action_dropped++;return true;}}
    if(!memcmp(wire,"SLT2",4)){if(++s->terminal_sent%3==0){s->terminal_dropped++;return true;}}
    if(s->encrypted_region){
        return sl_remote_stadium_semantic(&s->remote,now,wire,n,sealed,&sealed_len)==SL_OK&&emit_at(s,sealed,sealed_len,false,now);
    }
    return emit_at(s,wire,n,false,now);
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
    s->fd=-1;sl_auth_clear(&s->auth);sl_remote_clear(&s->remote);sl_relay_clear(&s->relay);
}
