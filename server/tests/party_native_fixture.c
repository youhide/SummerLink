/* Independent portable stand-in for the source-only N64 virtual mailbox.
 * The only communication is synthetic controller data/state receipts. */
#include "party_game.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void sample(unsigned t,unsigned p,uint8_t out[4]){
    out[0]=(uint8_t)(((t+p)%3u==0u)?0x80u:0u);out[1]=0;
    out[2]=(uint8_t)((int)((t*7u+p*13u)%161u)-80);
    out[3]=(uint8_t)((int)((t*11u+p*17u)%161u)-80);
}
int main(int argc,char **argv){
    assert(argc==3);
    unsigned port=(unsigned)strtoul(argv[1],NULL,10);
    bool corrupt=strcmp(argv[2],"corrupt")==0;
    assert(port<4);
    sl_party_game state;assert(sl_party_game_init(&state,15));
    for(unsigned tick=1;tick<=32;tick++){
        uint8_t local[4];sample(tick,port,local);
        printf("offer %u %02x%02x%02x%02x\n",tick,local[0],local[1],local[2],local[3]);fflush(stdout);
        char line[128],hex[33],end;
        unsigned confirm;
        if(!fgets(line,sizeof line,stdin))return 2;
        assert(sscanf(line,"bundle %u %32[0-9a-f]%c",&confirm,hex,&end)==3&&confirm==tick&&strlen(hex)==32&&end=='\n');
        uint8_t vector[16];
        for(unsigned i=0;i<16;i++){char pair[3]={hex[2*i],hex[2*i+1],0};vector[i]=(uint8_t)strtoul(pair,NULL,16);}
        assert(!memcmp(vector+4*port,local,4));
        assert(sl_party_game_step(&state,tick,vector));
        uint8_t snapshot[28];sl_party_game_snapshot(&state,snapshot);
        if(corrupt&&tick==2)snapshot[27]^=1;
        printf("applied %u ",tick);
        for(unsigned i=0;i<28;i++)printf("%02x",snapshot[i]);
        puts("");fflush(stdout);
        if(corrupt&&tick==2)return 3;
    }
    char line[128];
    if(!fgets(line,sizeof line,stdin)||strcmp(line,"done\n"))return 2;
    fprintf(stderr,"portable cartridge port %u: 32 confirmed state receipts\n",port);
    return 0;
}
