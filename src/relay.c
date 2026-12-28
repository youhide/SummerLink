#include "relay.h"
#include "provision.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

enum { RETRY_MS=250, TAG_HEX=64 };
static const char digits[]="0123456789abcdef";
static bool nonzero(const uint8_t *p,size_t n){uint8_t v=0;while(n--)v|=*p++;return v!=0;}
static bool varied_key(const uint8_t *key){uint8_t v=0;for(unsigned i=1;i<SL_AUTH_KEY;i++)v|=key[i]^key[0];return v!=0;}
static void hex(char *out,const uint8_t *p,size_t n){for(size_t i=0;i<n;i++){out[2*i]=digits[p[i]>>4];out[2*i+1]=digits[p[i]&15];}out[2*n]=0;}
static int digit(char c){if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;return -1;}
static bool unhex(const char *in,size_t chars,uint8_t *out,size_t n){
    if(chars!=n*2)return false;
    for(size_t i=0;i<n;i++){int a=digit(in[2*i]),b=digit(in[2*i+1]);if(a<0||b<0)return false;out[i]=(uint8_t)(a*16+b);}return true;
}
static uint64_t get64(const uint8_t *p){uint64_t n=0;for(unsigned i=0;i<8;i++)n=(n<<8)|p[i];return n;}
static bool counter(const char *text,uint64_t *out){uint8_t bytes[8];if(!unhex(text,strlen(text),bytes,8))return false;*out=get64(bytes);return *out&&*out!=UINT64_MAX;}
bool sl_relay_room(const char *room){
    if(!room||!*room||room[0]=='-')return false;
    size_t n=0;for(;room[n];n++){char c=room[n];if(n>=SL_RELAY_ROOM_MAX||!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-'))return false;}return true;
}
void sl_relay_clear(sl_relay *s){sl_secure_clear(s,sizeof *s);s->phase=SL_RELAY_FAILED;}
static sl_result fail(sl_relay *s){sl_relay_clear(s);return SL_BAD;}
static bool observe(sl_relay *s,uint64_t now){
    if(s->phase==SL_RELAY_FAILED)return false;
    if(now<s->last_time||now-s->started>=(s->stadium?SL_RELAY_STADIUM_LIFETIME_MS:SL_RELAY_LIFETIME_MS)||
       (s->phase!=SL_RELAY_READY&&now-s->started>=SL_RELAY_ADMISSION_MS)){(void)fail(s);return false;}
    s->last_time=now;return true;
}
static sl_result init_mode(sl_relay *s,const sl_crypto *crypto,const char *room,uint64_t session,unsigned player,
                        const uint8_t key[SL_AUTH_KEY],const uint8_t nonce[SL_AUTH_NONCE],uint64_t now,bool encrypted){
    sl_relay_clear(s);
    if(!crypto||!crypto->hmac||!crypto->equal||!sl_relay_room(room)||!session||player>1||
       !key||!nonce||!varied_key(key)||!nonzero(nonce,SL_AUTH_NONCE))return SL_BAD;
    s->crypto=*crypto;strcpy(s->room,room);s->session=session;s->player=player;s->encrypted=encrypted;
    memcpy(s->key,key,SL_AUTH_KEY);memcpy(s->client,nonce,SL_AUTH_NONCE);
    s->phase=SL_RELAY_HELLO;s->started=s->last_time=s->next_retry=now;
    return SL_OK;
}
sl_result sl_relay_init(sl_relay *s,const sl_crypto *crypto,const char *room,uint64_t session,unsigned player,
                        const uint8_t key[SL_AUTH_KEY],const uint8_t nonce[SL_AUTH_NONCE],uint64_t now){
    return init_mode(s,crypto,room,session,player,key,nonce,now,false);
}
sl_result sl_relay_init_encrypted(sl_relay *s,const sl_crypto *crypto,const char *room,uint64_t session,unsigned player,
                        const uint8_t key[SL_AUTH_KEY],const uint8_t nonce[SL_AUTH_NONCE],uint64_t now){
    return init_mode(s,crypto,room,session,player,key,nonce,now,true);
}
sl_result sl_relay_init_encrypted_private(sl_relay *s,const sl_crypto *crypto,const char *room,uint64_t session,unsigned player,
                        const uint8_t key[SL_AUTH_KEY],const uint8_t nonce[SL_AUTH_NONCE],uint64_t now,
                        uint32_t local,uint32_t mask,uint32_t regional){
    if(!sl_local_peer(local,mask,regional))return fail(s);
    sl_result r=init_mode(s,crypto,room,session,player,key,nonce,now,true);
    if(r==SL_OK){s->private_local=local;s->private_mask=mask;s->private_region=regional;}
    return r;
}
sl_result sl_relay_init_stadium_encrypted(sl_relay *s,const sl_crypto *crypto,const char *room,uint64_t session,unsigned player,
    const uint8_t key[SL_AUTH_KEY],const uint8_t nonce[SL_AUTH_NONCE],uint64_t now){
    sl_result r=sl_relay_init_encrypted(s,crypto,room,session,player,key,nonce,now);
    if(r==SL_OK)s->stadium=true;
    return r;
}
sl_result sl_relay_init_stadium_encrypted_private(sl_relay *s,const sl_crypto *crypto,const char *room,uint64_t session,unsigned player,
    const uint8_t key[SL_AUTH_KEY],const uint8_t nonce[SL_AUTH_NONCE],uint64_t now,uint32_t local,uint32_t mask,uint32_t regional){
    sl_result r=sl_relay_init_encrypted_private(s,crypto,room,session,player,key,nonce,now,local,mask,regional);
    if(r==SL_OK)s->stadium=true;
    return r;
}
static const char *protocol(const sl_relay *s){return s->encrypted?"SLR2":"SLR1";}
static sl_result seal(sl_relay *s,uint8_t out[SL_RELAY_MAX],int body_len,size_t *len){
    if(body_len<=0||(size_t)body_len+1+TAG_HEX>=SL_RELAY_MAX)return fail(s);
    uint8_t tag[SL_AUTH_TAG];
    if(!s->crypto.hmac(s->key,out,(size_t)body_len,tag)){sl_secure_clear(tag,sizeof tag);return fail(s);}
    out[body_len]=' ';hex((char*)out+body_len+1,tag,sizeof tag);sl_secure_clear(tag,sizeof tag);
    *len=(size_t)body_len+1+TAG_HEX;return SL_OK;
}
static bool sequence(sl_relay *s,uint64_t *seq){
    if(s->tx_seq==UINT64_MAX-1){(void)fail(s);return false;}*seq=++s->tx_seq;return true;
}
sl_result sl_relay_tick(sl_relay *s,uint64_t now,uint8_t out[SL_RELAY_MAX],size_t *len){
    *len=0;if(!observe(s,now))return SL_BAD;
    if(s->phase==SL_RELAY_READY||now<s->next_retry)return SL_WAIT;
    if(UINT64_MAX-now<RETRY_MS)return fail(s);
    s->next_retry=now+RETRY_MS;
    char nonce[33];hex(nonce,s->phase==SL_RELAY_HELLO?s->client:s->challenge,SL_AUTH_NONCE);
    int n;
    if(s->phase==SL_RELAY_HELLO)n=snprintf((char*)out,SL_RELAY_MAX,"%s hello %s %u %s",protocol(s),s->room,s->player,nonce);
    else if(s->phase==SL_RELAY_PROOF)n=snprintf((char*)out,SL_RELAY_MAX,"%s proof %s %u %s",protocol(s),s->room,s->player,nonce);
    else if(s->phase==SL_RELAY_PEER){
        if(!sequence(s,&s->query))return SL_BAD;
        n=snprintf((char*)out,SL_RELAY_MAX,"%s peer %s %u %s %016" PRIx64,protocol(s),s->room,s->player,nonce,s->query);
    }else return fail(s);
    return seal(s,out,n,len);
}
static bool inner_valid(const sl_relay *s,const uint8_t *p,size_t n,unsigned role){
    if(s->encrypted&&n>=SL_REMOTE_HEADER+SL_REMOTE_TAG&&!memcmp(p,SL_REMOTE_MAGIC,4)){
        size_t inner=((size_t)p[6]<<8)|p[7];uint64_t seq=get64(p+16);
        return n<=SL_REMOTE_MAX&&p[4]==role&&!p[5]&&get64(p+8)==s->session&&
            inner>=114&&inner<=SL_AUTH_MAX&&(inner-114)%4==0&&
            n==SL_REMOTE_HEADER+inner+SL_REMOTE_TAG&&seq&&seq<=SL_REMOTE_RECORD_LIMIT;
    }
    if(n<SL_AUTH_HEADER+SL_AUTH_TAG||n>SL_AUTH_MAX||memcmp(p,SL_AUTH_MAGIC,4)||p[5]!=role||p[7]||
       get64(p+8)!=s->session||n!=(size_t)SL_AUTH_HEADER+p[6]+SL_AUTH_TAG)return false;
    uint64_t seq=get64(p+16);
    if(p[4]==1||p[4]==2)return !p[6]&&!seq;
    return !s->encrypted&&p[4]==3&&p[6]>=26&&p[6]<=SL_UDP_MAX&&((p[6]-22)%4)==0&&seq&&seq!=UINT64_MAX;
}
static sl_result send_mode(sl_relay *s,uint64_t now,const uint8_t *inner,size_t inner_len,uint8_t out[SL_RELAY_MAX],size_t *len,bool encrypted){
    *len=0;if(s->encrypted!=encrypted||!observe(s,now))return SL_BAD;
    if(s->phase!=SL_RELAY_READY)return SL_WAIT;
    if(!inner||!inner_valid(s,inner,inner_len,s->player))return SL_BAD;
    uint64_t seq;if(!sequence(s,&seq))return SL_BAD;
    char challenge[33],payload[SL_REMOTE_MAX*2+1];hex(challenge,s->challenge,SL_AUTH_NONCE);hex(payload,inner,inner_len);
    int n=snprintf((char*)out,SL_RELAY_MAX,"%s data %s %u %s %016" PRIx64 " %s",protocol(s),s->room,s->player,challenge,seq,payload);
    return seal(s,out,n,len);
}
sl_result sl_relay_send(sl_relay *s,uint64_t now,const uint8_t *inner,size_t inner_len,uint8_t out[SL_RELAY_MAX],size_t *len){
    return send_mode(s,now,inner,inner_len,out,len,false);
}
sl_result sl_relay_send_encrypted(sl_relay *s,uint64_t now,const uint8_t *inner,size_t inner_len,uint8_t out[SL_RELAY_MAX],size_t *len){
    return send_mode(s,now,inner,inner_len,out,len,true);
}
static bool replay(sl_relay *s,uint64_t seq){
    if(seq>s->rx_high){uint64_t d=seq-s->rx_high;s->rx_seen=d>=64?1:(s->rx_seen<<d)|1;s->rx_high=seq;return true;}
    uint64_t age=s->rx_high-seq;if(age>=64)return false;
    uint64_t bit=UINT64_C(1)<<age;if(s->rx_seen&bit)return false;s->rx_seen|=bit;return true;
}
static bool endpoint(const char *p,uint32_t *address,uint16_t *port){
    /* Peer hint is never used to change our connected destination. Validate
       canonical IPv4 and a nonzero port, including loopback for host tests. */
    uint32_t ip=0;
    for(unsigned oct=0;oct<4;oct++){
        unsigned n=0,v=0;const char *start=p;
        while(*p>='0'&&*p<='9'){if(++n>3)return false;v=v*10+(unsigned)(*p++-'0');}
        if(!n||v>255||(n>1&&*start=='0')||*p++!=(oct==3?':':'.'))return false;
        ip=(ip<<8)|v;
    }
    unsigned n=0,v=0;const char *start=p;
    while(*p>='0'&&*p<='9'){if(++n>5)return false;v=v*10+(unsigned)(*p++-'0');}
    if(!n||!v||v>65535||*p||(n>1&&*start=='0'))return false;
    *address=ip;*port=(uint16_t)v;return true;
}
static bool peer_endpoint(const sl_relay *s,const char *text){
    uint32_t ip;uint16_t port;
    if(!endpoint(text,&ip,&port))return false;
    if(!s->encrypted)return true;
    if(!s->private_mask)return (ip>>24)==127;
    return port>=1024&&ip!=s->private_region&&sl_local_peer(s->private_local,s->private_mask,ip);
}
static sl_result receive_mode(sl_relay *s,uint64_t now,const uint8_t *wire,size_t wire_len,uint8_t *inner,size_t capacity,size_t *len,bool encrypted){
    *len=0;if(s->encrypted!=encrypted||!observe(s,now))return SL_BAD;
    if(!wire||wire_len>SL_RELAY_MAX||wire_len<=TAG_HEX+1)return SL_BAD;
    for(size_t i=0;i<wire_len;i++)if(wire[i]<32||wire[i]>126)return SL_BAD;
    size_t body_len=wire_len-TAG_HEX-1;if(wire[body_len]!=' ')return SL_BAD;
    uint8_t tag[SL_AUTH_TAG],expected[SL_AUTH_TAG];
    if(!unhex((const char*)wire+body_len+1,TAG_HEX,tag,sizeof tag))return SL_BAD;
    if(!s->crypto.hmac(s->key,wire,body_len,expected)){sl_secure_clear(tag,sizeof tag);sl_secure_clear(expected,sizeof expected);return fail(s);}
    bool valid=s->crypto.equal(tag,expected,sizeof tag);sl_secure_clear(tag,sizeof tag);sl_secure_clear(expected,sizeof expected);
    if(!valid)return SL_BAD;
    char body[SL_RELAY_MAX+1];memcpy(body,wire,body_len);body[body_len]=0;
    char *f[7]={body};size_t count=1;
    for(size_t i=0;i<body_len;i++)if(body[i]==' '){if(!i||body[i-1]==0||i+1==body_len||count==7)return SL_BAD;body[i]=0;f[count++]=body+i+1;}
    if(count<5||strcmp(f[0],protocol(s))||strcmp(f[2],s->room))return SL_STALE;
    char own=(char)('0'+s->player),other=(char)('1'-s->player);uint8_t nonce[SL_AUTH_NONCE];
    if(strlen(f[3])!=1||!unhex(f[4],strlen(f[4]),nonce,sizeof nonce))return SL_BAD;
    if(s->phase==SL_RELAY_HELLO&&count==6&&!strcmp(f[1],"challenge")&&f[3][0]==own&&
       !memcmp(nonce,s->client,sizeof nonce)){
        if(!unhex(f[5],strlen(f[5]),nonce,sizeof nonce)||!nonzero(nonce,sizeof nonce))return SL_BAD;
        memcpy(s->challenge,nonce,sizeof nonce);s->phase=SL_RELAY_PROOF;s->next_retry=now;return SL_WAIT;
    }
    if(memcmp(nonce,s->challenge,sizeof nonce))return SL_STALE;
    if(s->phase==SL_RELAY_PROOF&&count==5&&!strcmp(f[1],"ack")&&f[3][0]==own){
        s->phase=SL_RELAY_PEER;s->next_retry=now;return SL_WAIT;
    }
    uint64_t seq;
    if(s->phase==SL_RELAY_PEER&&count==7&&!strcmp(f[1],"peer-at")&&f[3][0]==own&&
       counter(f[5],&seq)&&seq==s->query&&peer_endpoint(s,f[6])){s->phase=SL_RELAY_READY;return SL_WAIT;}
    if(s->phase!=SL_RELAY_READY||count!=7||strcmp(f[1],"from")||f[3][0]!=other||!counter(f[5],&seq))return SL_STALE;
    size_t n=strlen(f[6]);if(n%2||n/2>capacity||!unhex(f[6],n,inner,n/2)||!inner_valid(s,inner,n/2,1-s->player))return SL_BAD;
    if(!replay(s,seq))return SL_STALE;
    *len=n/2;return SL_OK;
}

sl_result sl_relay_receive(sl_relay *s,uint64_t now,const uint8_t *wire,size_t wire_len,uint8_t inner[SL_AUTH_MAX],size_t *len){
    return receive_mode(s,now,wire,wire_len,inner,SL_AUTH_MAX,len,false);
}
sl_result sl_relay_receive_encrypted(sl_relay *s,uint64_t now,const uint8_t *wire,size_t wire_len,uint8_t inner[SL_REMOTE_MAX],size_t *len){
    return receive_mode(s,now,wire,wire_len,inner,SL_REMOTE_MAX,len,true);
}
