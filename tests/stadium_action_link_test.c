#define _POSIX_C_SOURCE 200809L
#include "emulator_link.h"
#include <assert.h>
#include <openssl/rand.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <time.h>
static int peer(unsigned role,unsigned p0,unsigned p1,const char *key,bool mismatch){
    sl_emulator_link link;
    if(!sl_emulator_link_open(&link,role,role?p1:p0,role?p0:p1,key))return 1;
    uint32_t input[2];
    for(unsigned i=0;i<4;i++)assert(sl_emulator_link_exchange(&link,i*2+role+1,input));
    for(unsigned n=1;n<=16;n++){
        if(role&&n%3==0){struct timespec t={.tv_nsec=30000000};nanosleep(&t,0);}
        sl_action local={link.auth.session,UINT64_C(0x81234000)+n+(mismatch&&role&&n==4),n,
            (uint8_t)role,3,SL_ACTION_MOVE,(uint8_t)((n+role)%4)};
        sl_action remote;
        bool ok=sl_emulator_link_action(&link,&local,&remote);
        if(mismatch&&n==4){assert(!ok);sl_emulator_link_close(&link);return 0;}
        assert(ok&&remote.role==1-role&&remote.slot==(n+1-role)%4&&remote.decision==n&&remote.digest==local.digest);
    }
    assert(link.action_dropped&&link.action_next==17);
    sl_emulator_link_close(&link);return 0;
}
int main(void){
    char file[]="/tmp/sl-action-XXXXXX";int fd=mkstemp(file);assert(fd>=0&&fchmod(fd,0600)==0);
    uint8_t key[40];assert(RAND_bytes(key,sizeof key)==1&&write(fd,key,sizeof key)==(ssize_t)sizeof key&&close(fd)==0);
    unsigned p0=40000u+(unsigned)getpid()%10000u*2u,p1=p0+1;
    for(unsigned scenario=0;scenario<2;scenario++){
        pid_t child=fork();assert(child>=0);
        if(!child)_exit(peer(1,p0,p1,file,scenario!=0));
        int a=peer(0,p0,p1,file,scenario!=0),status;
        assert(waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==0&&a==0);
        p0+=2;p1+=2;
    }
    unlink(file);puts("Semantic action transport: 16 real authenticated decisions under delay/loss/reordering and mismatched pre-state rejection passed");
}
