#include "provision.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const char fixture_key[]="0102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20";
static sl_setup_event line(sl_setup *s,const char *p,uint64_t now) {
    while(*p)assert(sl_setup_feed(s,(uint8_t)*p++,now)==SL_SETUP_NONE);
    return sl_setup_feed(s,'\n',now);
}
static bool zero(const void *p,size_t n) {
    const uint8_t *b=p;while(n--)if(*b++)return false;return true;
}
static void valid(sl_setup *s,uint64_t now) {
    assert(line(s,"Local WiFi",now)==SL_SETUP_ADVANCE);
    assert(line(s,"pass word!",now)==SL_SETUP_ADVANCE);
    assert(zero(s->line,sizeof s->line));
    assert(line(s,"192.168.20.42",now)==SL_SETUP_ADVANCE);
    assert(line(s,"",now)==SL_SETUP_ADVANCE);
    assert(line(s,"42465",now)==SL_SETUP_ADVANCE);
    assert(line(s,"1",now)==SL_SETUP_ADVANCE);
    assert(line(s,"0xabcdef1234567890",now)==SL_SETUP_ADVANCE);
    assert(line(s,fixture_key,now)==SL_SETUP_ADVANCE);
    assert(s->field==SL_SETUP_CONFIRM);
}
static void fields(void) {
    sl_setup s;sl_runtime_config config;
    sl_setup_init(&s,true,0);
    assert(line(&s,"",1)==SL_SETUP_INVALID);
    for(unsigned i=0;i<33;i++)assert(sl_setup_feed(&s,'a',2)==SL_SETUP_NONE);
    assert(sl_setup_feed(&s,'\n',2)==SL_SETUP_INVALID && zero(s.line,sizeof s.line));
    assert(sl_setup_feed(&s,'N',3)==SL_SETUP_NONE);
    assert(sl_setup_feed(&s,'o',3)==SL_SETUP_NONE);
    assert(sl_setup_feed(&s,8,3)==SL_SETUP_NONE);
    assert(sl_setup_feed(&s,'4',3)==SL_SETUP_NONE);
    assert(sl_setup_feed(&s,'\r',3)==SL_SETUP_ADVANCE);
    assert(sl_setup_feed(&s,'\n',3)==SL_SETUP_NONE && s.field==SL_SETUP_PASSWORD);
    assert(!strcmp(s.config.ssid,"N4"));
    assert(line(&s,"short",4)==SL_SETUP_INVALID);
    for(unsigned i=0;i<64;i++)assert(sl_setup_feed(&s,'p',5)==SL_SETUP_NONE);
    assert(sl_setup_feed(&s,'\n',5)==SL_SETUP_INVALID && zero(s.line,sizeof s.line));
    assert(sl_setup_feed(&s,0,6)==SL_SETUP_NONE);
    assert(sl_setup_feed(&s,'\n',6)==SL_SETUP_INVALID);
    assert(line(&s,"abcdefgh",7)==SL_SETUP_ADVANCE);
    const char *bad_ips[]={"8.8.8.8","127.0.0.1","169.254.1.1","172.15.1.1","172.32.0.1","10.1.1","10.1.1.256","10.1.01.1","10.1.1.1.","10.1.1.-1","10.1.1.1:22"," 10.1.1.1"};
    for(size_t i=0;i<sizeof bad_ips/sizeof bad_ips[0];i++)assert(line(&s,bad_ips[i],8)==SL_SETUP_INVALID);
    assert(line(&s,"172.31.1.2",8)==SL_SETUP_ADVANCE);
    const char *bad_ports[]={"0","1023","65536","999999","-1","abc"," 1234"};
    for(size_t i=0;i<sizeof bad_ports/sizeof bad_ports[0];i++) assert(line(&s,bad_ports[i],9)==SL_SETUP_INVALID);
    assert(line(&s,"1024",9)==SL_SETUP_ADVANCE);
    assert(line(&s,"65535",9)==SL_SETUP_ADVANCE);
    assert(line(&s,"2",10)==SL_SETUP_INVALID);
    assert(line(&s,"01",10)==SL_SETUP_INVALID);
    assert(line(&s,"0",10)==SL_SETUP_ADVANCE);
    const char *bad_sessions[]={"","0","0x","0x0","-1","foo","10000000000000000","0x12345678901234567"};
    for(size_t i=0;i<sizeof bad_sessions/sizeof bad_sessions[0];i++)assert(line(&s,bad_sessions[i],11)==SL_SETUP_INVALID);
    assert(line(&s,"FFFFFFFFFFFFFFFF",11)==SL_SETUP_ADVANCE);
    for(unsigned i=0;i<65;i++)assert(sl_setup_feed(&s,'a',11)==SL_SETUP_NONE);
    assert(sl_setup_feed(&s,'\n',11)==SL_SETUP_INVALID && zero(s.line,sizeof s.line));
    assert(line(&s,"0000000000000000000000000000000000000000000000000000000000000000",11)==SL_SETUP_INVALID);
    assert(line(&s,"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",11)==SL_SETUP_INVALID);
    assert(line(&s,"0102030405060708",11)==SL_SETUP_INVALID);
    assert(line(&s,"0102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f2z",11)==SL_SETUP_INVALID);
    assert(line(&s,fixture_key,11)==SL_SETUP_ADVANCE && zero(s.line,sizeof s.line));
    assert(!sl_setup_take(&s,&config));
    assert(line(&s,"start",12)==SL_SETUP_INVALID);
    assert(line(&s,"START",12)==SL_SETUP_AUTHORIZED && !sl_setup_take(&s,NULL) && sl_setup_take(&s,&config));
    assert(config.lan && config.peer_ipv4==0xac1f0102u && config.local_port==1024 && config.peer_port==65535 &&
        config.player==0 && config.session==UINT64_MAX);
    assert(zero(&s.config,sizeof s.config)&&zero(s.line,sizeof s.line));
    assert(!sl_setup_take(&s,&config));sl_secure_clear(&config,sizeof config);assert(zero(&config,sizeof config));
}
static void aborts(void) {
    sl_setup s;sl_runtime_config cfg;
    sl_setup_init(&s,true,0);valid(&s,1);
    assert(line(&s,"RESTART",2)==SL_SETUP_RESTART && s.field==SL_SETUP_SSID);
    assert(zero(s.config.password,sizeof s.config.password)&&zero(s.config.secret,sizeof s.config.secret));
    valid(&s,3);assert(line(&s,"ABORT",4)==SL_SETUP_ABORT && zero(&s.config,sizeof s.config));
    assert(!sl_setup_take(&s,&cfg));
    sl_setup_init(&s,true,5);assert(line(&s,"SSID",6)==SL_SETUP_ADVANCE);
    assert(sl_setup_feed(&s,'x',7)==SL_SETUP_NONE);
    assert(sl_setup_feed(&s,3,7)==SL_SETUP_ABORT && zero(s.line,sizeof s.line) && zero(&s.config,sizeof s.config));
    sl_setup_init(&s,true,0);valid(&s,1);assert(sl_setup_tick(&s,300000)==SL_SETUP_ABORT && zero(&s.config,sizeof s.config));
    sl_setup_init(&s,true,10);assert(sl_setup_tick(&s,9)==SL_SETUP_ABORT);
    sl_setup_init(&s,true,0);
    assert(line(&s,"SSID",1)==SL_SETUP_ADVANCE);
    assert(line(&s,"abcdefgh",1)==SL_SETUP_ADVANCE);
    assert(line(&s,"10.0.0.2",1)==SL_SETUP_ADVANCE);
    assert(line(&s,"",1)==SL_SETUP_ADVANCE&&line(&s,"",1)==SL_SETUP_ADVANCE);
    assert(line(&s,"0",1)==SL_SETUP_ADVANCE&&line(&s,"1",1)==SL_SETUP_ADVANCE);
    assert(s.field==SL_SETUP_SECRET);
    for(unsigned i=0;i<31;i++)assert(sl_setup_feed(&s,(uint8_t)fixture_key[i],2)==SL_SETUP_NONE);
    assert(sl_setup_feed(&s,3,2)==SL_SETUP_ABORT && zero(&s.config,sizeof s.config)&&zero(s.line,sizeof s.line));
    sl_setup_init(&s,false,0);assert(s.field==SL_SETUP_CONFIRM&&!sl_setup_take(&s,&cfg));
    assert(line(&s,"START",1)==SL_SETUP_AUTHORIZED&&sl_setup_take(&s,&cfg));assert(!cfg.lan);
    sl_setup_init(&s,true,0);valid(&s,1);assert(line(&s,"START",2)==SL_SETUP_AUTHORIZED&&sl_setup_take(&s,&cfg));
    assert(cfg.local_port==42464 && cfg.peer_port==42465 && cfg.player==1 && cfg.session==UINT64_C(0xabcdef1234567890));
    assert(!strcmp(cfg.ssid,"Local WiFi") && !strcmp(cfg.password,"pass word!"));
    for(unsigned i=0;i<32;i++)assert(cfg.secret[i]==i+1);
    sl_secure_clear(&cfg,sizeof cfg);
}
static void subnet(void) {
    assert(sl_local_peer(0xc0a80102u,0xffffff00u,0xc0a801feu));
    assert(sl_local_peer(0x0a000102u,0xffff0000u,0x0a00ff02u));
    assert(!sl_local_peer(0xc0a80102u,0xffffff00u,0xc0a80202u));
    assert(!sl_local_peer(0xc0a80102u,0xffffff00u,0xc0a80102u));
    assert(!sl_local_peer(0xc0a80102u,0xffffff00u,0xc0a801ffu));
    assert(!sl_local_peer(0xc0a80102u,0xffffff00u,0xc0a80100u));
    assert(!sl_local_peer(0xc0a80100u,0xffffff00u,0xc0a801feu));
    assert(!sl_local_peer(0xc0a80102u,0xffff00ffu,0xc0a801feu));
    assert(!sl_local_peer(0xc0a80102u,0,0x0a000102u));
    assert(!sl_local_peer(0x08080808u,0xffffff00u,0x08080809u));
    /* Private endpoints are insufficient if the entire connected prefix is not private. */
    assert(!sl_local_peer(0x0a000102u,0xfe000000u,0x0a000103u));
    assert(!sl_local_peer(0xac100102u,0xffe00000u,0xac100103u));
    assert(!sl_local_peer(0xc0a80102u,0xfffe0000u,0xc0a80103u));
    assert(sl_local_peer(0xac100102u,0xfff00000u,0xac1f0103u));
    assert(sl_local_peer(0x0a000102u,0xff000000u,0x0aff0103u));
    assert(sl_local_binding_matches(0xc0a80102u,0xffffff00u,0xc0a80103u,0xc0a80102u,0xffffff00u));
    assert(!sl_local_binding_matches(0xc0a80102u,0xffffff00u,0xc0a80103u,0xc0a80104u,0xffffff00u));
    assert(!sl_local_binding_matches(0xc0a80102u,0xffffff00u,0xc0a80103u,0xc0a80102u,0xffff0000u));
    assert(!sl_local_binding_matches(0xc0a80102u,0xffffff00u,0xc0a80103u,0,0));
    assert(!sl_local_binding_matches(0xc0a80102u,0xfffe0000u,0xc0a80103u,0xc0a80102u,0xfffe0000u));

}
static void fuzz(void) {
    uint32_t rng=0x12345678;unsigned aborted=0;
    for(unsigned cycle=0;cycle<512;cycle++) {
        sl_setup s;sl_setup_init(&s,true,0);
        for(unsigned i=0;i<256;i++) {
            rng=rng*1664525u+1013904223u;
            sl_setup_event event=sl_setup_feed(&s,(uint8_t)(rng>>24),i);
            assert(s.used<sizeof s.line);
            if(event==SL_SETUP_ABORT){assert(zero(&s.config,sizeof s.config)&&zero(s.line,sizeof s.line));aborted++;break;}
            assert(s.field!=SL_SETUP_READY);
        }
        sl_setup_cancel(&s);assert(zero(&s.config,sizeof s.config)&&zero(s.line,sizeof s.line));
    }
    printf("Randomized setup streams: 512; control aborts: %u; bounded field parser and zeroization checked\n",aborted);
}
static void relay_mode(void){
    sl_setup s;sl_runtime_config cfg;
    sl_setup_init_mode(&s,true,true,0);assert(s.field==SL_SETUP_MODE);
    assert(line(&s,"AUTO",1)==SL_SETUP_INVALID);
    assert(line(&s,"DIRECT",1)==SL_SETUP_ADVANCE);valid(&s,1);
    assert(line(&s,"RESTART",2)==SL_SETUP_RESTART&&s.field==SL_SETUP_MODE);
    assert(line(&s,"RELAY",2)==SL_SETUP_ADVANCE);
    assert(line(&s,"Local WiFi",2)==SL_SETUP_ADVANCE);
    assert(line(&s,"pass word!",2)==SL_SETUP_ADVANCE);
    assert(line(&s,"192.168.20.42",2)==SL_SETUP_ADVANCE);
    assert(line(&s,"",2)==SL_SETUP_ADVANCE);
    assert(line(&s,"42465",2)==SL_SETUP_ADVANCE);
    assert(line(&s,"1",2)==SL_SETUP_ADVANCE);
    assert(line(&s,"0xabcdef1234567890",2)==SL_SETUP_ADVANCE);
    assert(line(&s,fixture_key,2)==SL_SETUP_ADVANCE&&s.field==SL_SETUP_ROOM);
    assert(line(&s,"-invalid",2)==SL_SETUP_INVALID);
    assert(line(&s,"room too long",2)==SL_SETUP_INVALID);
    assert(line(&s,"room-a",2)==SL_SETUP_ADVANCE&&s.field==SL_SETUP_RELAY_SECRET);
    assert(line(&s,fixture_key,2)==SL_SETUP_INVALID&&zero(s.config.relay_secret,32));
    const char relay_key[]="202122232425262728292a2b2c2d2e2f303132333435363738393a3b3c3d3e3f";
    assert(line(&s,relay_key,2)==SL_SETUP_ADVANCE&&s.field==SL_SETUP_CONFIRM);
    assert(line(&s,"START",2)==SL_SETUP_AUTHORIZED&&sl_setup_take(&s,&cfg));
    assert(cfg.relay&&strcmp(cfg.room,"room-a")==0&&cfg.relay_secret[0]==0x20&&cfg.secret[0]==1);
    sl_secure_clear(&cfg,sizeof cfg);assert(zero(&s.config,sizeof s.config));
}
static void encrypted_mode(void){
    sl_setup s;sl_runtime_config cfg;
    sl_setup_init_features(&s,false,true,true,0);assert(s.field==SL_SETUP_ABORTED);
    sl_setup_init_mode(&s,true,true,0);
    assert(line(&s,"RELAY_ENCRYPTED",1)==SL_SETUP_INVALID);
    sl_setup_init_features(&s,true,true,true,0);
    assert(line(&s,"DIRECT",1)==SL_SETUP_INVALID);
    assert(line(&s,"RELAY",1)==SL_SETUP_INVALID);
    assert(line(&s,"RELAY_ENCRYPTED",1)==SL_SETUP_ADVANCE);
    assert(line(&s,"Local WiFi",1)==SL_SETUP_ADVANCE);
    assert(line(&s,"pass word!",1)==SL_SETUP_ADVANCE);
    assert(line(&s,"8.8.8.8",1)==SL_SETUP_INVALID);
    assert(line(&s,"192.168.20.42",1)==SL_SETUP_ADVANCE);
    assert(line(&s,"",1)==SL_SETUP_ADVANCE&&line(&s,"",1)==SL_SETUP_ADVANCE);
    assert(line(&s,"0",1)==SL_SETUP_ADVANCE&&line(&s,"1",1)==SL_SETUP_ADVANCE);
    assert(line(&s,fixture_key,1)==SL_SETUP_ADVANCE&&line(&s,"room-a",1)==SL_SETUP_ADVANCE);
    assert(line(&s,fixture_key,1)==SL_SETUP_INVALID&&zero(s.config.relay_secret,32));
    const char relay_key[]="202122232425262728292a2b2c2d2e2f303132333435363738393a3b3c3d3e3f";
    assert(line(&s,relay_key,1)==SL_SETUP_ADVANCE&&!sl_setup_take(&s,&cfg));
    assert(line(&s,"RESTART",2)==SL_SETUP_RESTART&&s.field==SL_SETUP_MODE&&s.encrypted_enabled&&zero(s.config.secret,32));
    assert(line(&s,"RELAY",2)==SL_SETUP_INVALID);
    assert(line(&s,"RELAY_ENCRYPTED",2)==SL_SETUP_ADVANCE);
    assert(line(&s,"Local WiFi",2)==SL_SETUP_ADVANCE&&line(&s,"pass word!",2)==SL_SETUP_ADVANCE);
    assert(line(&s,"192.168.20.42",2)==SL_SETUP_ADVANCE);
    assert(line(&s,"",2)==SL_SETUP_ADVANCE&&line(&s,"",2)==SL_SETUP_ADVANCE);
    assert(line(&s,"1",2)==SL_SETUP_ADVANCE&&line(&s,"1",2)==SL_SETUP_ADVANCE);
    assert(line(&s,fixture_key,2)==SL_SETUP_ADVANCE&&line(&s,"room-a",2)==SL_SETUP_ADVANCE);
    assert(line(&s,relay_key,2)==SL_SETUP_ADVANCE&&!sl_setup_take(&s,&cfg));
    assert(line(&s,"START",2)==SL_SETUP_AUTHORIZED&&sl_setup_take(&s,&cfg)&&cfg.encrypted&&cfg.relay);
    assert(memcmp(cfg.secret,cfg.relay_secret,32)&&zero(s.config.secret,32));
    sl_secure_clear(&cfg,sizeof cfg);
}
static void stadium_mode(void){
    sl_setup s;sl_runtime_config cfg;
    sl_setup_init_stadium(&s,false,0);assert(s.field==SL_SETUP_ABORTED);
    sl_setup_init_stadium(&s,true,0);
    assert(line(&s,"DIRECT",1)==SL_SETUP_INVALID);
    assert(line(&s,"RELAY",1)==SL_SETUP_INVALID);
    assert(line(&s,"RELAY_ENCRYPTED",1)==SL_SETUP_INVALID);
    for(unsigned i=0;i<2;i++){
        assert(line(&s,"STADIUM",1+i)==SL_SETUP_ADVANCE);
        assert(line(&s,"Local WiFi",1+i)==SL_SETUP_ADVANCE&&line(&s,"pass word!",1+i)==SL_SETUP_ADVANCE);
        assert(line(&s,"8.8.8.8",1+i)==SL_SETUP_INVALID);
        assert(line(&s,"192.168.20.42",1+i)==SL_SETUP_ADVANCE);
        assert(line(&s,"",1+i)==SL_SETUP_ADVANCE&&line(&s,"",1+i)==SL_SETUP_ADVANCE);
        assert(line(&s,"1",1+i)==SL_SETUP_ADVANCE&&line(&s,"1",1+i)==SL_SETUP_ADVANCE);
        assert(line(&s,fixture_key,1+i)==SL_SETUP_ADVANCE&&!sl_setup_take(&s,&cfg));
        if(i==0)assert(line(&s,"RESTART",2)==SL_SETUP_RESTART&&s.stadium_enabled&&s.field==SL_SETUP_MODE&&zero(s.config.secret,32));
    }
    assert(line(&s,"START",2)==SL_SETUP_AUTHORIZED&&sl_setup_take(&s,&cfg));
    assert(cfg.stadium&&!cfg.relay&&!cfg.encrypted&&zero(s.config.secret,32));
    sl_secure_clear(&cfg,sizeof cfg);
}
static void stadium_relay_mode(void){
    sl_setup s;sl_runtime_config cfg;
    sl_setup_init_stadium_relay(&s,false,0);assert(s.field==SL_SETUP_ABORTED);
    sl_setup_init_stadium_relay(&s,true,0);
    assert(line(&s,"STADIUM",1)==SL_SETUP_INVALID);
    assert(line(&s,"RELAY_ENCRYPTED",1)==SL_SETUP_INVALID);
    assert(line(&s,"DIRECT",1)==SL_SETUP_INVALID);
    const char relay_key[]="202122232425262728292a2b2c2d2e2f303132333435363738393a3b3c3d3e3f";
    for(unsigned i=0;i<2;i++){
        assert(line(&s,"STADIUM_RELAY",1+i)==SL_SETUP_ADVANCE);
        assert(line(&s,"Local WiFi",1+i)==SL_SETUP_ADVANCE&&line(&s,"pass word!",1+i)==SL_SETUP_ADVANCE);
        assert(line(&s,"8.8.8.8",1+i)==SL_SETUP_INVALID);
        assert(line(&s,"192.168.20.42",1+i)==SL_SETUP_ADVANCE);
        assert(line(&s,"",1+i)==SL_SETUP_ADVANCE&&line(&s,"",1+i)==SL_SETUP_ADVANCE);
        assert(line(&s,"1",1+i)==SL_SETUP_ADVANCE&&line(&s,"1",1+i)==SL_SETUP_ADVANCE);
        assert(line(&s,fixture_key,1+i)==SL_SETUP_ADVANCE&&line(&s,"room-a",1+i)==SL_SETUP_ADVANCE);
        assert(line(&s,fixture_key,1+i)==SL_SETUP_INVALID&&zero(s.config.relay_secret,32));
        assert(line(&s,relay_key,1+i)==SL_SETUP_ADVANCE&&!sl_setup_take(&s,&cfg));
        if(i==0)assert(line(&s,"RESTART",2)==SL_SETUP_RESTART&&s.stadium_relay_enabled&&s.field==SL_SETUP_MODE&&zero(s.config.secret,32));
    }
    assert(line(&s,"START",2)==SL_SETUP_AUTHORIZED&&sl_setup_take(&s,&cfg));
    assert(cfg.stadium&&cfg.relay&&cfg.encrypted&&memcmp(cfg.secret,cfg.relay_secret,32)&&zero(s.config.secret,32));
    sl_secure_clear(&cfg,sizeof cfg);
}
static void party_mode(void){
    sl_setup s;sl_runtime_config cfg;
    sl_setup_init_party(&s,false,0);assert(s.field==SL_SETUP_ABORTED);
    sl_setup_init_party(&s,true,0);
    assert(line(&s,"DIRECT",1)==SL_SETUP_INVALID&&line(&s,"STADIUM",1)==SL_SETUP_INVALID);
    for(unsigned pass=0;pass<2;pass++){
        assert(line(&s,"PARTY",1+pass)==SL_SETUP_ADVANCE);
        assert(line(&s,"Local WiFi",1+pass)==SL_SETUP_ADVANCE&&line(&s,"pass word!",1+pass)==SL_SETUP_ADVANCE);
        assert(line(&s,"8.8.8.8",1+pass)==SL_SETUP_INVALID);
        assert(line(&s,"192.168.20.42",1+pass)==SL_SETUP_ADVANCE);
        assert(line(&s,"42464",1+pass)==SL_SETUP_ADVANCE&&line(&s,"42465",1+pass)==SL_SETUP_ADVANCE);
        assert(line(&s,"4",1+pass)==SL_SETUP_INVALID&&line(&s,"3",1+pass)==SL_SETUP_ADVANCE);
        assert(line(&s,"4",1+pass)==SL_SETUP_INVALID&&line(&s,"2",1+pass)==SL_SETUP_ADVANCE);
        assert(line(&s,"3",1+pass)==SL_SETUP_INVALID&&line(&s,"14",1+pass)==SL_SETUP_INVALID);
        assert(line(&s,"15",1+pass)==SL_SETUP_ADVANCE&&line(&s,"0123456789abcdef",1+pass)==SL_SETUP_ADVANCE);
        assert(line(&s,fixture_key,1+pass)==SL_SETUP_ADVANCE&&!sl_setup_take(&s,&cfg));
        if(pass==0)assert(line(&s,"RESTART",2)==SL_SETUP_RESTART&&s.party_enabled&&s.field==SL_SETUP_MODE&&zero(s.config.secret,32));
    }
    assert(line(&s,"START",2)==SL_SETUP_AUTHORIZED&&sl_setup_take(&s,&cfg));
    assert(cfg.party&&cfg.encrypted&&!cfg.relay&&!cfg.stadium&&cfg.player==3&&cfg.party_port==2&&cfg.party_mask==15&&zero(s.config.secret,32));
    sl_secure_clear(&cfg,sizeof cfg);puts("PARTY role/port/mask and explicit START passed");
}
int main(void){fields();aborts();subnet();fuzz();relay_mode();encrypted_mode();stadium_mode();stadium_relay_mode();party_mode();puts("PASS");return 0;}
