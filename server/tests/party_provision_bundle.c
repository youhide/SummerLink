#include "provision.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(int argc,char **argv){
    assert(argc==5);
    sl_runtime_config records[4];
    for(unsigned role=0;role<4;role++){
        FILE *f=fopen(argv[role+1],"rb");assert(f);
        sl_setup setup;sl_setup_init_party(&setup,true,0);
        int byte;size_t count=0;
        while((byte=fgetc(f))!=EOF){
            assert(++count<512);sl_setup_event e=sl_setup_feed(&setup,(uint8_t)byte,1);assert(e==SL_SETUP_NONE||e==SL_SETUP_ADVANCE);
        }
        assert(fclose(f)==0&&setup.field==SL_SETUP_CONFIRM&&!sl_setup_take(&setup,&records[role]));
        const char *start="START\n";while(*start){sl_setup_event e=sl_setup_feed(&setup,(uint8_t)*start++,2);assert(e==SL_SETUP_NONE||e==SL_SETUP_AUTHORIZED);}
        assert(sl_setup_take(&setup,&records[role]));
        assert(records[role].party&&records[role].encrypted&&!records[role].relay&&!records[role].stadium);
        assert(records[role].player==role&&records[role].party_mask==15);
        assert(records[role].peer_ipv4==0xc0a82801u&&records[role].peer_port==42464);
        sl_setup_cancel(&setup);
    }
    for(unsigned i=0;i<4;i++)for(unsigned j=i+1;j<4;j++){
        assert(records[i].session==records[j].session&&records[i].party_port!=records[j].party_port);
        assert(memcmp(records[i].secret,records[j].secret,32));
    }
    sl_secure_clear(records,sizeof records);puts("Four generated PARTY UART configurations: exact roles and mask, explicit START only");
    return 0;
}
