#include "party_game.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void sample(unsigned tick,unsigned port,uint8_t out[4]){
    out[0]=(uint8_t)(((tick+port)%3u==0u)?0x80u:0u);out[1]=0;
    out[2]=(uint8_t)((int)((tick*7u+port*13u)%161u)-80);
    out[3]=(uint8_t)((int)((tick*11u+port*17u)%161u)-80);
}
int main(int argc,char **argv){
    assert(argc==3);
    const unsigned mask=(unsigned)strtoul(argv[1],NULL,10),ticks=(unsigned)strtoul(argv[2],NULL,10);
    assert(mask<=15&&ticks<=3600);
    sl_party_game game;assert(sl_party_game_init(&game,(uint8_t)mask));
    uint8_t bytes[16],snapshot[28];
    for(unsigned t=1;t<=ticks;t++){
        memset(bytes,0,sizeof bytes);
        for(unsigned p=0;p<4;p++)if(mask&(1u<<p))sample(t,p,bytes+4*p);
        assert(sl_party_game_step(&game,t,bytes));
    }
    sl_party_game_snapshot(&game,snapshot);
    uint8_t before[28];memcpy(before,snapshot,sizeof before);
    // Duplicate tick must never mutate state.
    assert(!sl_party_game_step(&game,ticks,bytes));
    sl_party_game_snapshot(&game,snapshot);
    assert(!memcmp(before,snapshot,sizeof before));
    if(mask!=15){
        assert(sl_party_game_init(&game,(uint8_t)mask));
        sl_party_game_snapshot(&game,before);
        memset(bytes,0,sizeof bytes);
        for(unsigned p=0;p<4;p++)if(!(mask&(1u<<p))){bytes[4*p]=1;break;}
        assert(!sl_party_game_step(&game,1,bytes));
        sl_party_game_snapshot(&game,snapshot);assert(!memcmp(before,snapshot,sizeof before));
    }
    // Print the final valid game snapshot, not credentials.
    assert(sl_party_game_init(&game,(uint8_t)mask));
    for(unsigned t=1;t<=ticks;t++){
        memset(bytes,0,sizeof bytes);
        for(unsigned p=0;p<4;p++)if(mask&(1u<<p))sample(t,p,bytes+4*p);
        assert(sl_party_game_step(&game,t,bytes));
    }
    sl_party_game_snapshot(&game,snapshot);
    for(unsigned i=0;i<sizeof snapshot;i++)printf("%02x",snapshot[i]);
    puts("");
    return 0;
}
