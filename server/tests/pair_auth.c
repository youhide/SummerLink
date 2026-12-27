/* Test the generated owner-private UART streams using the actual firmware
   parser and portable game/region auth. No device or socket is opened. */
#include "provision.h"
#include "auth.h"
#include "relay.h"
#include "crypto_openssl.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void read_fields(const char *path,sl_runtime_config *cfg,bool direct){
    FILE *f=fopen(path,"rb");assert(f);
    sl_setup setup;sl_setup_init_mode(&setup,true,!direct,0);
    int byte;size_t count=0;
    while((byte=fgetc(f))!=EOF){
        assert(++count<=512);
        sl_setup_event e=sl_setup_feed(&setup,(uint8_t)byte,1);
        assert(e==SL_SETUP_ADVANCE||e==SL_SETUP_NONE);
    }
    assert(!ferror(f)&&fclose(f)==0);
    /* The generated artifact must not authorize anything automatically. */
    assert(setup.field==SL_SETUP_CONFIRM&&!sl_setup_take(&setup,cfg));
    const char *start="START\n";
    while(*start){sl_setup_event e=sl_setup_feed(&setup,(uint8_t)*start++,2);assert(e==SL_SETUP_NONE||e==SL_SETUP_AUTHORIZED);}
    assert(sl_setup_take(&setup,cfg));
    assert(cfg->lan&&cfg->relay==!direct);
    sl_setup_cancel(&setup);sl_secure_clear(&setup,sizeof setup);
}
int main(int argc,char **argv){
    assert(argc==3||argc==4);bool direct=argc==4;sl_runtime_config cfg[2];
    read_fields(argv[1],&cfg[0],direct);read_fields(argv[2],&cfg[1],direct);
    assert(cfg[0].player==0&&cfg[1].player==1);
    assert(cfg[0].session==cfg[1].session&&cfg[0].session);
    if(direct){
        assert(cfg[0].peer_ipv4==0xc0a8050bu&&cfg[1].peer_ipv4==0xc0a8050au);
        assert(cfg[0].local_port==cfg[1].peer_port&&cfg[1].local_port==cfg[0].peer_port);
    }else{
        assert(cfg[0].peer_ipv4==cfg[1].peer_ipv4&&cfg[0].peer_port==cfg[1].peer_port);
        assert(!strcmp(cfg[0].room,cfg[1].room));
    }
    assert(!memcmp(cfg[0].secret,cfg[1].secret,32));
    if(!direct)assert(memcmp(cfg[0].relay_secret,cfg[1].relay_secret,32));
    sl_auth auth[2];sl_relay relay[2];uint8_t nonce[2][16];
    for(unsigned i=0;i<2;i++){
        assert(memcmp(cfg[i].secret,cfg[i].relay_secret,32));
        memset(nonce[i],(int)i+1,16);
        assert(sl_auth_init(&auth[i],&sl_test_openssl,cfg[i].session,i,cfg[i].secret,nonce[i],0)==SL_OK);
        if(!direct){
        assert(sl_relay_init(&relay[i],&sl_test_openssl,cfg[i].room,cfg[i].session,i,cfg[i].relay_secret,nonce[i],0)==SL_OK);
        uint8_t wire[SL_RELAY_MAX];size_t len=0;
        assert(sl_relay_tick(&relay[i],0,wire,&len)==SL_OK&&len>0);
        }
    }
    uint64_t now=0;
    for(unsigned round=0;round<40&&!(auth[0].established&&auth[1].established);round++,now+=50){
        for(unsigned p=0;p<2;p++){
            uint8_t wire[SL_AUTH_MAX],inner[SL_UDP_MAX];size_t n=0,len=0;
            sl_result r=sl_auth_control(&auth[p],now,wire,&n);
            if(r==SL_WAIT)continue;
            assert(r==SL_OK);
            r=sl_auth_receive(&auth[1-p],now,wire,n,inner,&len);
            assert((r==SL_WAIT||r==SL_STALE)&&!len);
        }
    }
    assert(auth[0].established&&auth[1].established);
    for(unsigned p=0;p<2;p++){
        sl_input sample={(uint16_t)(123+p),(int8_t)p,(int8_t)(-1)};
        uint8_t plain[SL_UDP_MAX],wire[SL_AUTH_MAX],verified[SL_UDP_MAX];size_t n=sl_encode(plain,cfg[p].session,p,0,&sample,1),sealed,len;
        assert(n&&sl_auth_input(&auth[p],now,plain,n,wire,&sealed)==SL_OK);
        wire[sealed-1]^=1;
        assert(sl_auth_receive(&auth[1-p],now,wire,sealed,verified,&len)==SL_BAD&&!len);
        wire[sealed-1]^=1;
        assert(sl_auth_receive(&auth[1-p],now,wire,sealed,verified,&len)==SL_OK&&len==n&&!memcmp(plain,verified,n));
        assert(sl_auth_receive(&auth[1-p],now,wire,sealed,verified,&len)==SL_STALE&&!len);
    }
    for(unsigned p=0;p<2;p++){sl_auth_clear(&auth[p]);if(!direct)sl_relay_clear(&relay[p]);sl_secure_clear(&cfg[p],sizeof cfg[p]);}
    puts(direct?"generated direct pair: firmware parser, explicit START gate, complementary peers and mutual SLN3 auth: PASS":"generated role pair: firmware parser, explicit START gate, independent SLR1 keys and mutual SLN3 auth: PASS");
}
