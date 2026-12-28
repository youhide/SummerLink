#include "provision.h"
#include <string.h>

enum { SETUP_LIMIT_MS=300000, DEFAULT_PORT=42464 };
void sl_secure_clear(void *p,size_t n) {
    volatile uint8_t *bytes=p;
    while(n--) *bytes++=0;
}
static void clear_line(sl_setup *s) {
    sl_secure_clear(s->line,sizeof s->line);s->used=0;s->invalid=false;
}
void sl_setup_cancel(sl_setup *s) {
    clear_line(s);sl_secure_clear(&s->config,sizeof s->config);
    s->field=SL_SETUP_ABORTED;s->skip_lf=false;
}
void sl_setup_init_features(sl_setup *s,bool lan,bool relay_enabled,bool encrypted_enabled,uint64_t now) {
    sl_secure_clear(s,sizeof *s);s->lan=lan;s->config.lan=lan;s->relay_enabled=lan&&relay_enabled;
    s->encrypted_enabled=encrypted_enabled;
    if(encrypted_enabled&&(!lan||!relay_enabled)){sl_setup_cancel(s);return;}
    s->last_time=now;s->field=lan?(s->relay_enabled?SL_SETUP_MODE:SL_SETUP_SSID):SL_SETUP_CONFIRM;
    if(UINT64_MAX-now<SETUP_LIMIT_MS)sl_setup_cancel(s);
    else s->deadline=now+SETUP_LIMIT_MS;
}
void sl_setup_init_party(sl_setup *s,bool lan,uint64_t now){
    sl_setup_init_features(s,lan,false,false,now);
    if(!lan){sl_setup_cancel(s);return;}
    if(s->field!=SL_SETUP_ABORTED){s->party_enabled=true;s->field=SL_SETUP_MODE;}
}
void sl_setup_init_stadium(sl_setup *s,bool lan,uint64_t now){
    sl_setup_init_features(s,lan,false,false,now);
    if(!lan){sl_setup_cancel(s);return;}
    if(s->field!=SL_SETUP_ABORTED){s->stadium_enabled=true;s->field=SL_SETUP_MODE;}
}
void sl_setup_init_stadium_relay(sl_setup *s,bool lan,uint64_t now){
    sl_setup_init_features(s,lan,true,true,now);
    if(s->field!=SL_SETUP_ABORTED)s->stadium_relay_enabled=true;
}
void sl_setup_init_mode(sl_setup *s,bool lan,bool relay_enabled,uint64_t now){sl_setup_init_features(s,lan,relay_enabled,false,now);}
void sl_setup_init(sl_setup *s,bool lan,uint64_t now){sl_setup_init_mode(s,lan,false,now);}
sl_setup_event sl_setup_tick(sl_setup *s,uint64_t now) {
    if(s->field==SL_SETUP_ABORTED)return SL_SETUP_ABORT;
    if(s->field==SL_SETUP_CONSUMED)return SL_SETUP_NONE;
    if(now<s->last_time || now>=s->deadline) {sl_setup_cancel(s);return SL_SETUP_ABORT;}
    s->last_time=now;return SL_SETUP_NONE;
}
bool sl_private_ipv4(uint32_t ip) {
    return (ip>>24)==10 || (ip>>20)==0xac1 || (ip>>16)==0xc0a8;
}
bool sl_local_peer(uint32_t local,uint32_t mask,uint32_t peer) {
    uint32_t hosts=~mask;
    if(!sl_private_ipv4(local) || !sl_private_ipv4(peer) || !mask ||
        (hosts&(hosts+1)) || local==peer || (local&mask)!=(peer&mask))return false;
    /* Reject masks that make any public range directly reachable. */
    uint32_t network=local&mask;
    if(!sl_private_ipv4(network)||!sl_private_ipv4(network|hosts))return false;
    uint32_t local_host=local&hosts,peer_host=peer&hosts;
    return local_host && local_host!=hosts && peer_host && peer_host!=hosts;
}
bool sl_local_binding_matches(uint32_t bound_ip,uint32_t bound_mask,uint32_t peer,
                             uint32_t current_ip,uint32_t current_mask) {
    return bound_ip==current_ip && bound_mask==current_mask &&
        sl_local_peer(current_ip,current_mask,peer);
}
static bool parse_ipv4(const uint8_t *p,size_t n,uint32_t *out) {
    uint32_t ip=0;size_t i=0;
    for(unsigned oct=0;oct<4;oct++) {
        unsigned v=0,digits=0;size_t begin=i;
        while(i<n && p[i]>='0' && p[i]<='9') {
            if(++digits>3)return false;
            v=v*10+(unsigned)(p[i++]-'0');
            if(v>255)return false;
        }
        if(!digits || (digits>1 && p[begin]=='0'))return false;
        ip=(ip<<8)|v;
        if(oct<3 && (i==n || p[i++]!='.'))return false;
    }
    if(i!=n || !sl_private_ipv4(ip))return false;
    *out=ip;return true;
}
static bool parse_port(const uint8_t *p,size_t n,uint16_t *out) {
    if(!n){*out=DEFAULT_PORT;return true;}
    if(n>5)return false;
    unsigned v=0;
    for(size_t i=0;i<n;i++) {
        if(p[i]<'0'||p[i]>'9')return false;
        v=v*10+(unsigned)(p[i]-'0');
    }
    if(v<1024||v>65535)return false;
    *out=(uint16_t)v;return true;
}
static bool parse_session(const uint8_t *p,size_t n,uint64_t *out) {
    size_t i=0;if(n>=2 && p[0]=='0' && (p[1]=='x'||p[1]=='X'))i=2;
    if(i==n || n-i>16)return false;
    uint64_t v=0;
    for(;i<n;i++) {
        unsigned digit;
        if(p[i]>='0'&&p[i]<='9')digit=p[i]-'0';
        else if(p[i]>='a'&&p[i]<='f')digit=p[i]-'a'+10;
        else if(p[i]>='A'&&p[i]<='F')digit=p[i]-'A'+10;
        else return false;
        v=(v<<4)|digit;
    }
    if(!v)return false;
    *out=v;return true;
}
static int hex_digit(uint8_t c) {
    if(c>='0'&&c<='9')return c-'0';
    if(c>='a'&&c<='f')return c-'a'+10;
    if(c>='A'&&c<='F')return c-'A'+10;
    return -1;
}
static bool parse_secret(const uint8_t *p,size_t n,uint8_t out[32]) {
    if(n!=64)return false;
    uint8_t key[32];bool valid=true;
    for(unsigned i=0;i<32;i++) {
        int hi=hex_digit(p[2*i]),lo=hex_digit(p[2*i+1]);
        if(hi<0||lo<0){valid=false;break;}
        key[i]=(uint8_t)((hi<<4)|lo);
    }
    if(valid) {
        uint8_t variation=0;
        for(unsigned i=1;i<32;i++)variation|=key[i]^key[0];
        valid=variation!=0;
    }
    if(valid)memcpy(out,key,sizeof key);
    sl_secure_clear(key,sizeof key);return valid;
}
static sl_setup_event finish(sl_setup *s,uint64_t now) {
    if(s->invalid){clear_line(s);return SL_SETUP_INVALID;}
    bool ok=false;sl_setup_field next=s->field;
    switch(s->field) {
    case SL_SETUP_MODE:
        if(s->party_enabled){
            if(s->used==5&&!memcmp(s->line,"PARTY",5)){s->config.party=s->config.encrypted=true;ok=true;}
        }else if(s->stadium_relay_enabled){
            if(s->used==13&&!memcmp(s->line,"STADIUM_RELAY",13)){s->config.stadium=s->config.relay=s->config.encrypted=true;ok=true;}
        }else if(s->stadium_enabled){
            if(s->used==7&&!memcmp(s->line,"STADIUM",7)){s->config.stadium=true;ok=true;}
        }else if(s->encrypted_enabled){
            if(s->used==15&&!memcmp(s->line,"RELAY_ENCRYPTED",15)){s->config.relay=true;s->config.encrypted=true;ok=true;}
        }else{
            if(s->used==6&&!memcmp(s->line,"DIRECT",6)){s->config.relay=false;ok=true;}
            if(s->used==5&&!memcmp(s->line,"RELAY",5)){s->config.relay=true;ok=true;}
        }
        next=SL_SETUP_SSID;break;
    case SL_SETUP_SSID:
        if(s->used>=1 && s->used<=32) {
            memcpy(s->config.ssid,s->line,s->used);s->config.ssid[s->used]=0;
            ok=true;next=SL_SETUP_PASSWORD;
        }break;
    case SL_SETUP_PASSWORD:
        if(s->used>=8 && s->used<=63) {
            memcpy(s->config.password,s->line,s->used);s->config.password[s->used]=0;
            ok=true;next=SL_SETUP_PEER;
        }break;
    case SL_SETUP_PEER:
        ok=parse_ipv4(s->line,s->used,&s->config.peer_ipv4);next=SL_SETUP_LOCAL_PORT;break;
    case SL_SETUP_LOCAL_PORT:
        ok=parse_port(s->line,s->used,&s->config.local_port);next=SL_SETUP_PEER_PORT;break;
    case SL_SETUP_PEER_PORT:
        ok=parse_port(s->line,s->used,&s->config.peer_port);next=SL_SETUP_PLAYER;break;
    case SL_SETUP_PLAYER:
        ok=s->used==1 && s->line[0]>='0' && s->line[0]<=(s->config.party?'3':'1');
        if(ok)s->config.player=(uint8_t)(s->line[0]-'0');
        next=s->config.party?SL_SETUP_PARTY_PORT:SL_SETUP_SESSION;break;
    case SL_SETUP_PARTY_PORT:
        ok=s->config.party&&s->used==1&&s->line[0]>='0'&&s->line[0]<='3';
        if(ok)s->config.party_port=(uint8_t)(s->line[0]-'0');
        next=SL_SETUP_PARTY_MASK;break;
    case SL_SETUP_PARTY_MASK:{
        unsigned mask=0;
        ok=s->config.party&&s->used>=1&&s->used<=2;
        for(size_t i=0;i<s->used&&ok;i++){
            if(s->line[i]<'0'||s->line[i]>'9')ok=false;
            else mask=mask*10+(unsigned)(s->line[i]-'0');
        }
        unsigned count=0;for(unsigned i=0;i<4;i++)count+=(mask>>i)&1u;
        ok=ok&&mask<=15&&count>=2&&s->config.player<count&&(mask&(1u<<s->config.party_port));
        if(ok)s->config.party_mask=(uint8_t)mask;
        next=SL_SETUP_SESSION;break;
    }
    case SL_SETUP_SESSION:
        ok=parse_session(s->line,s->used,&s->config.session);next=SL_SETUP_SECRET;break;
    case SL_SETUP_SECRET:
        ok=parse_secret(s->line,s->used,s->config.secret);next=s->config.relay?SL_SETUP_ROOM:SL_SETUP_CONFIRM;break;
    case SL_SETUP_ROOM:
        if(s->used&&s->used<=16&&s->line[0]!='-'){
            ok=true;
            for(size_t i=0;i<s->used;i++){uint8_t c=s->line[i];if(!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-'))ok=false;}
            if(ok){memcpy(s->config.room,s->line,s->used);s->config.room[s->used]=0;}
        }
        next=SL_SETUP_RELAY_SECRET;break;
    case SL_SETUP_RELAY_SECRET:
        ok=parse_secret(s->line,s->used,s->config.relay_secret);
        if(ok&&!memcmp(s->config.relay_secret,s->config.secret,32)){sl_secure_clear(s->config.relay_secret,32);ok=false;}
        next=SL_SETUP_CONFIRM;break;
    case SL_SETUP_CONFIRM:
        if(s->used==5&&!memcmp(s->line,"START",5)) {
            clear_line(s);s->field=SL_SETUP_READY;return SL_SETUP_AUTHORIZED;
        }
        if(s->used==5&&!memcmp(s->line,"ABORT",5)) {
            sl_setup_cancel(s);return SL_SETUP_ABORT;
        }
        if(s->used==7&&!memcmp(s->line,"RESTART",7)) {
            bool lan=s->lan,relay_enabled=s->relay_enabled,encrypted_enabled=s->encrypted_enabled;
            if(s->party_enabled)sl_setup_init_party(s,lan,now);
            else if(s->stadium_relay_enabled)sl_setup_init_stadium_relay(s,lan,now);
            else if(s->stadium_enabled)sl_setup_init_stadium(s,lan,now);
            else sl_setup_init_features(s,lan,relay_enabled,encrypted_enabled,now);
            return SL_SETUP_RESTART;
        }
        break;
    default:return SL_SETUP_NONE;
    }
    clear_line(s);
    if(!ok)return SL_SETUP_INVALID;
    s->field=next;return SL_SETUP_ADVANCE;
}
sl_setup_event sl_setup_feed(sl_setup *s,uint8_t byte,uint64_t now) {
    sl_setup_event event=sl_setup_tick(s,now);
    if(event!=SL_SETUP_NONE || s->field==SL_SETUP_CONSUMED)return event;
    if(byte==3 || byte==4) {sl_setup_cancel(s);return SL_SETUP_ABORT;}
    if(s->field==SL_SETUP_READY)return SL_SETUP_NONE;
    if(s->skip_lf) {s->skip_lf=false;if(byte=='\n')return SL_SETUP_NONE;}
    if(byte=='\r'||byte=='\n') {
        event=finish(s,now);
        if(byte=='\r' && s->field!=SL_SETUP_ABORTED)s->skip_lf=true;
        return event;
    }
    if(byte==8||byte==127) {
        if(s->used){s->line[--s->used]=0;}return SL_SETUP_NONE;
    }
    if(byte<32 || (byte>=128 && s->field!=SL_SETUP_SSID)) {s->invalid=true;return SL_SETUP_NONE;}
    size_t max=s->field==SL_SETUP_SSID?32:s->field==SL_SETUP_PASSWORD?63:sizeof s->line-1;
    if(s->used>=max){s->invalid=true;return SL_SETUP_NONE;}
    s->line[s->used++]=byte;return SL_SETUP_NONE;
}
bool sl_setup_take(sl_setup *s,sl_runtime_config *out) {
    if(s->field!=SL_SETUP_READY||!out)return false;
    *out=s->config;sl_secure_clear(&s->config,sizeof s->config);clear_line(s);
    s->field=SL_SETUP_CONSUMED;return true;
}
