#define _POSIX_C_SOURCE 200809L
#include "emulator_link.h"
#include <assert.h>
#include <openssl/rand.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <string.h>
static void be(uint8_t *p,uint64_t x,unsigned n){
    for(unsigned i=0;i<n;i++)p[i]=(uint8_t)(x>>(8*(n-i-1)));
}
static void forged(sl_emulator_link *s){
    uint8_t p[100]={0};
    memcpy(p,"SLT1",4);p[4]=(uint8_t)s->role;p[6]=1;
    be(p+8,s->auth.session,8);be(p+16,1,8);be(p+24,15,4);be(p+28,0xdead,8);
    memcpy(p+36,s->auth.nonce,16);memcpy(p+52,s->auth.peer,16);
    /* Deliberately invalid tag: must not alter terminal state. */
    assert(send(s->fd,p,sizeof p,0)==(ssize_t)sizeof p);
}
static int peer(unsigned role,unsigned p0,unsigned p1,const char *key,bool mismatch){
    sl_emulator_link s;
    if(!sl_emulator_link_open(&s,role,role?p1:p0,role?p0:p1,key))return 1;
    uint32_t pair[2];
    for(unsigned i=0;i<16;i++){
        assert(sl_emulator_link_exchange(&s,i*2+role+1,pair));
        assert(pair[0]==i*2+1&&pair[1]==i*2+2);
        if(i==8)forged(&s);
    }
    assert(!s.terminal_failed);
    /* The genuine peer may already have reached the end. A forged message
       cannot set its distinct wrong frame or digest. */
    assert(!s.remote_end||(s.remote_end_frame==16&&s.remote_outcome==(mismatch&&!role?999:123)));
    bool marked=sl_emulator_link_mark_outcome(&s,1,mismatch&&role?999:123);
    if(mismatch&&!marked){assert(s.terminal_failed);sl_emulator_link_close(&s);return 0;}
    assert(marked);
    if(!mismatch&&role){
        assert(sl_emulator_link_exchange(&s,0,pair)&&pair[0]==0&&pair[1]==0);
        assert(sl_emulator_link_exchange(&s,0,pair)&&pair[0]==0&&pair[1]==0);
        assert(s.terminal_fill==2);
    }
    bool ok=sl_emulator_link_finish(&s);
    if(mismatch){assert(!ok);assert(!s.terminal_fill);}
    else{
        assert(ok&&s.remote_ack&&s.remote_end&&s.terminal_dropped);
        assert(s.end_frame==(role?18:16)&&s.remote_end_frame==(role?16:18));
    }
    sl_emulator_link_close(&s);return 0;
}
int main(void){
    char file[]="/tmp/sl-terminal-XXXXXX";
    int fd=mkstemp(file);assert(fd>=0&&fchmod(fd,0600)==0);
    uint8_t key[40];assert(RAND_bytes(key,sizeof key)==1);
    assert(write(fd,key,sizeof key)==(ssize_t)sizeof key&&close(fd)==0);
    unsigned p0=40000u+(unsigned)getpid()%10000u*2u,p1=p0+1;
    for(unsigned scenario=0;scenario<2;scenario++){
        pid_t child=fork();assert(child>=0);
        if(!child)_exit(peer(1,p0,p1,file,scenario!=0));
        int a=peer(0,p0,p1,file,scenario!=0),status;
        assert(waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==0&&a==0);
        p0+=2;p1+=2;
    }
    unlink(file);
    puts("Terminal domain: authenticated outcome agreement, two bounded released-control polls, forged-tag rejection, deliberate terminal loss and conflicting outcome abort passed");
    return 0;
}
