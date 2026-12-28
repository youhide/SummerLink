/* Test the generated owner-private UART streams using the actual firmware
   parser and portable game/region auth. No device or socket is opened. */
#include "provision.h"
#include "auth.h"
#include "relay.h"
#include "crypto_openssl.h"
#include "crypto_gcm_openssl.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void read_fields(const char *path,sl_runtime_config *cfg,bool direct,bool encrypted,bool stadium){
    FILE *f=fopen(path,"rb");assert(f);
    sl_setup setup;if(stadium)sl_setup_init_stadium_relay(&setup,true,0);else sl_setup_init_features(&setup,true,!direct,encrypted,0);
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
    assert(cfg->lan&&cfg->relay==!direct&&cfg->encrypted==encrypted&&cfg->stadium==stadium);
    sl_setup_cancel(&setup);sl_secure_clear(&setup,sizeof setup);
}
static void encrypted_pair(sl_runtime_config cfg[2],bool stadium){
    sl_remote peer[2];sl_relay relay[2];
    for(unsigned i=0;i<2;i++){
        uint8_t nonce[16];memset(nonce,(int)i+1,sizeof nonce);
        assert((stadium?sl_remote_init_stadium:sl_remote_init)(&peer[i],&sl_test_openssl,&sl_openssl_gcm,cfg[i].session,i,cfg[i].secret,nonce,0)==SL_OK);
        assert((stadium?sl_relay_init_stadium_encrypted_private:sl_relay_init_encrypted_private)(&relay[i],&sl_test_openssl,cfg[i].room,cfg[i].session,i,
            cfg[i].relay_secret,nonce,0,0xc0a8050bu+i,0xffffff00u,cfg[i].peer_ipv4)==SL_OK);
        uint8_t wire[SL_RELAY_MAX];size_t n;
        assert(sl_relay_tick(&relay[i],0,wire,&n)==SL_OK&&!memcmp(wire,"SLR2 hello ",11));
    }
    uint64_t now=0;
    for(unsigned round=0;round<40&&!(peer[0].ready&&peer[1].ready);round++,now+=50){
        for(unsigned i=0;i<2;i++){
            uint8_t wire[SL_REMOTE_MAX],out[SL_STADIUM_WIRE_MAX];size_t n,len;sl_remote_kind kind;
            sl_result r=sl_remote_control(&peer[i],now,wire,&n);
            if(r==SL_WAIT)continue;
            assert(r==SL_OK);
            r=stadium?sl_remote_stadium_receive(&peer[1-i],now,wire,n,out,&len,&kind):sl_remote_receive(&peer[1-i],now,wire,n,out,&len);
            assert((r==SL_WAIT||r==SL_STALE)&&!len);
        }
    }
    for(unsigned i=0;i<2;i++){
        assert(peer[i].ready);
        sl_input sample={1,2,-3};uint8_t plain[SL_UDP_MAX],wire[SL_REMOTE_MAX],out[SL_STADIUM_WIRE_MAX];sl_remote_kind kind;
        size_t n=sl_encode(plain,cfg[i].session,i,0,&sample,1),len=0,sealed;
        assert(sl_remote_input(&peer[i],now,plain,n,wire,&sealed)==SL_OK);
        wire[sealed-1]^=1;assert((stadium?sl_remote_stadium_receive(&peer[1-i],now,wire,sealed,out,&len,&kind):sl_remote_receive(&peer[1-i],now,wire,sealed,out,&len))==SL_BAD&&!len);
        wire[sealed-1]^=1;assert((stadium?sl_remote_stadium_receive(&peer[1-i],now,wire,sealed,out,&len,&kind):sl_remote_receive(&peer[1-i],now,wire,sealed,out,&len))==SL_OK&&len==n&&!memcmp(out,plain,n));
        assert((stadium?sl_remote_stadium_receive(&peer[1-i],now,wire,sealed,out,&len,&kind):sl_remote_receive(&peer[1-i],now,wire,sealed,out,&len))==SL_STALE&&!len);
    }
    for(unsigned i=0;i<2;i++){sl_remote_clear(&peer[i]);sl_relay_clear(&relay[i]);sl_secure_clear(&cfg[i],sizeof cfg[i]);}
    puts(stadium?"generated Stadium relay pair: firmware parser, explicit START gate, private SLR2 roles and separate SLE1 auth: PASS":"generated encrypted pair: firmware parser, explicit START gate, private SLR2 roles and SLE1 auth: PASS");
}
/* Actual generated credentials across a cold reset, including deliberately
   repeated fixture nonces: old-session traffic cannot mutate new replay state. */
static void rematch_auth(char **argv){
    sl_runtime_config cfg[2][2];sl_remote peer[2][2];
    for(unsigned m=0;m<2;m++)for(unsigned r=0;r<2;r++){
        read_fields(argv[(m?4:1)+r],&cfg[m][r],false,true,true);
        uint8_t nonce[16];memset(nonce,(int)r+1,sizeof nonce);
        assert(sl_remote_init_stadium(&peer[m][r],&sl_test_openssl,&sl_openssl_gcm,
            cfg[m][r].session,r,cfg[m][r].secret,nonce,0)==SL_OK);
    }
    assert(cfg[0][0].session!=cfg[1][0].session);
    uint8_t late[SL_REMOTE_MAX],wire[SL_REMOTE_MAX],out[SL_STADIUM_WIRE_MAX];size_t n,len,old_len;
    sl_remote_kind kind;
    assert(sl_remote_control(&peer[0][0],0,late,&old_len)==SL_OK);
    assert(sl_remote_stadium_receive(&peer[1][1],0,late,old_len,out,&len,&kind)==SL_STALE&&!len&&!peer[1][1].ready);
    for(unsigned m=0;m<2;m++){
        for(unsigned round=0; round<40&&!(peer[m][0].ready&&peer[m][1].ready);round++){
            for(unsigned r=0;r<2;r++){
                uint64_t now=(uint64_t)round*50;
                sl_result res=sl_remote_control(&peer[m][r],now,wire,&n);
                if(res==SL_WAIT)continue;
                assert(res==SL_OK);
                res=sl_remote_stadium_receive(&peer[m][1-r],now,wire,n,out,&len,&kind);
                assert((res==SL_WAIT||res==SL_STALE)&&!len);
            }
        }
        assert(peer[m][0].ready&&peer[m][1].ready);
    }
    sl_input sample={1,2,-3};uint8_t plain[SL_UDP_MAX];
    n=sl_encode(plain,cfg[0][0].session,0,0,&sample,1);
    assert(sl_remote_input(&peer[0][0],2000,plain,n,late,&old_len)==SL_OK);
    uint64_t high=peer[1][1].auth.rx_high, seen=peer[1][1].auth.rx_seen;
    assert(sl_remote_stadium_receive(&peer[1][1],2000,late,old_len,out,&len,&kind)==SL_BAD&&!len);
    assert(peer[1][1].auth.rx_high==high&&peer[1][1].auth.rx_seen==seen);
    n=sl_encode(plain,cfg[1][0].session,0,0,&sample,1);
    assert(sl_remote_input(&peer[1][0],2000,plain,n,wire,&old_len)==SL_OK);
    assert(sl_remote_stadium_receive(&peer[1][1],2000,wire,old_len,out,&len,&kind)==SL_OK&&len==n&&!memcmp(out,plain,n));
    for(unsigned m=0;m<2;m++)for(unsigned r=0;r<2;r++)sl_remote_clear(&peer[m][r]);
    sl_secure_clear(cfg,sizeof cfg);
    puts("retired encrypted packets and mixed session rejected");
}
int main(int argc,char **argv){
    if(argc==6&&!strcmp(argv[3],"stadium")){rematch_auth(argv);return 0;}
    assert(argc==3||argc==4);bool stadium=argc==4&&!strcmp(argv[3],"stadium");bool encrypted=stadium||(argc==4&&!strcmp(argv[3],"encrypted"));bool direct=argc==4&&!encrypted;sl_runtime_config cfg[2];
    read_fields(argv[1],&cfg[0],direct,encrypted,stadium);read_fields(argv[2],&cfg[1],direct,encrypted,stadium);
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
    if(encrypted){encrypted_pair(cfg,stadium);return 0;}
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
