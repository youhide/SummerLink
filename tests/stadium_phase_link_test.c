#define _POSIX_C_SOURCE 200809L
#include "emulator_link.h"
#include <assert.h>
#include <openssl/rand.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static uint64_t ms(void){struct timespec t;assert(clock_gettime(CLOCK_MONOTONIC,&t)==0);return (uint64_t)t.tv_sec*1000+(uint64_t)t.tv_nsec/1000000;}
static void pause_ms(unsigned v){struct timespec t={.tv_sec=v/1000,.tv_nsec=(long)(v%1000)*1000000};nanosleep(&t,NULL);}
static uint32_t sample(unsigned role,unsigned frame){return (frame+1)*0x10000u+role*0x0100u+role+1;}
static int peer(unsigned role,unsigned fast,unsigned local,unsigned remote,const char *key,const char *cred){
    sl_emulator_link s;
    assert(cred?sl_emulator_link_open_stadium_relay(&s,role,local,remote,key,cred):sl_emulator_link_open(&s,role,local,remote,key));
    enum { FRONTIER=8 };
    if(role==fast){s.suppress_menu=true;s.suppress_menu_frame=FRONTIER-1;s.suppress_tail_count=3;}
    uint32_t pair[2];uint64_t sum=0,max=0,final=0;
    for(unsigned f=0;f<FRONTIER;f++){
        if(role!=fast&&f%2)pause_ms(11);
        uint64_t start=ms();assert(sl_emulator_link_exchange(&s,sample(role,f),pair));uint64_t dt=ms()-start;
        assert(pair[0]==sample(0,f)&&pair[1]==sample(1,f));
        if(f&&f<FRONTIER-1){sum+=dt;if(dt>max)max=dt;}if(f==FRONTIER-1)final=dt;
    }
    sl_phase phase={s.lockstep.session,FRONTIER,(uint8_t)role};uint8_t p[SL_STADIUM_WIRE_MAX],out[SL_STADIUM_WIRE_MAX];size_t n;
    assert(sl_phase_encode(p,&phase));assert(sl_emulator_link_bridge_phase(&s,p,SL_PHASE_SIZE));
    /* No new raw input after phase, even if a caller tries. */
    assert(!sl_emulator_link_exchange(&s,0,pair)&&s.lockstep.next==FRONTIER);
    sl_action a={s.lockstep.session,UINT64_C(0x5a0123),1,(uint8_t)role,3,SL_ACTION_MOVE,(uint8_t)(role+1)},b;
    assert(sl_action_encode(p,&a));uint64_t start=ms();
    assert(sl_emulator_link_bridge_local(&s,p,SL_ACTION_SIZE,out,&n));uint64_t action=ms()-start;
    assert(sl_action_decode(out,n,&b)&&b.role==1-role&&b.slot==2-role&&s.bridge.remote_frontier==FRONTIER);
    assert(s.lockstep.next==FRONTIER&&s.bridge.next==2&&!s.bridge.failed);
    if(role==fast)assert(s.menu_retries>=4&&s.suppress_tail_count==0);
    else assert(final>=40); /* three omitted 20ms retries, then authentic recovery */
    unsigned attempts=s.menu_retries;for(uint64_t until=ms()+300;ms()<until;){assert(sl_emulator_link_bridge_idle(&s));pause_ms(2);}
    assert(attempts==s.menu_retries); /* authenticated phase stops old-window replay */
    printf("role %u fast %u menu avg %.2fms max %llums final %llums action %llums tail retries %u\n",role,fast,(double)sum/(FRONTIER-2),(unsigned long long)max,(unsigned long long)final,(unsigned long long)action,s.menu_retries);fflush(stdout);
    sl_emulator_link_close(&s);return 0;
}
int main(int argc,char **argv){
    if(argc==7)return peer((unsigned)strtoul(argv[1],NULL,10),(unsigned)strtoul(argv[2],NULL,10),(unsigned)strtoul(argv[3],NULL,10),(unsigned)strtoul(argv[4],NULL,10),argv[5],argv[6]);
    assert(argc==1);
    char file[]="/tmp/sl-phase-race-XXXXXX";int fd=mkstemp(file);assert(fd>=0&&fchmod(fd,0600)==0);
    uint8_t key[40];assert(RAND_bytes(key,sizeof key)==1&&write(fd,key,sizeof key)==(ssize_t)sizeof key&&close(fd)==0);
    unsigned p0=40000u+(unsigned)getpid()%10000u*2u,p1=p0+1;
    for(unsigned fast=0;fast<2;fast++){
        pid_t pid=fork();assert(pid>=0);if(!pid)_exit(peer(1,fast,p1,p0,file,NULL));
        assert(peer(0,fast,p0,p1,file,NULL)==0);int status;assert(waitpid(pid,&status,0)==pid&&WIFEXITED(status)&&WEXITSTATUS(status)==0);p0+=2;p1+=2;
    }
    unlink(file);puts("Final raw loss/phase overtaking recovered in both directions without accepting new gameplay input");return 0;
}
