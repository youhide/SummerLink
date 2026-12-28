#include "stadium_runtime.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
enum { SCR=0x1fff0000,ARG0=0x1fff0004,ARG1=0x1fff0008,ID=0x1fff000c,KEY=0x1fff0010,RX=0x1ffe0000,TX=0x1ffe0080 };
typedef struct {
    uint32_t arg[2],reply[2];
    uint8_t rx[128],tx[128],out[128];
    size_t pending,received,offered;
    unsigned accesses,unlocks;
    bool online,blocked;
} device;
static bool read32(void *ctx,uint32_t a,uint32_t *v){
    device *d=ctx;d->accesses++;
    if(a==ID)*v=0x53437632;
    else if(a==SCR)*v=d->blocked?0x80000000:0;
    else if(a==ARG0||a==ARG1)*v=d->reply[(a-ARG0)/4];
    else{
        if(a<RX||a>=RX+128||(a&3))return false;
        size_t i=a-RX;*v=0;
        for(unsigned j=0;j<4&&i+j<d->received;j++)*v|=(uint32_t)d->rx[i+j]<<(24-8*j);
    }
    return true;
}
static bool write32(void *ctx,uint32_t a,uint32_t v){
    device *d=ctx;d->accesses++;
    if(a==KEY){d->unlocks++;return d->unlocks<=3;}
    if(a==ARG0||a==ARG1){d->arg[(a-ARG0)/4]=v;return true;}
    if(a==SCR){
        d->reply[0]=d->reply[1]=0;
        if(v=='u'){
            if(!d->online)d->reply[0]=0x20000000;
            else if(d->pending){d->reply[0]=2;d->reply[1]=(uint32_t)d->pending;}
        }else if(v=='m'){
            if(d->arg[0]!=RX||d->arg[1]!=d->pending||d->pending>128)return false;
            d->received=d->pending;d->pending=0;
        }else if(v=='U'){if(d->offered)d->reply[0]=0x80000000;}
        else if(v=='M'){
            size_t n=d->arg[1]&0xffffff;
            if(d->arg[0]!=TX||d->arg[1]>>24!=2||n>128||d->offered)return false;
            memcpy(d->out,d->tx,n);d->offered=n;
        }else return false;
        return true;
    }
    if(a<TX||a>=TX+128||(a&3))return false;
    size_t i=a-TX;
    for(unsigned j=0;j<4;j++)d->tx[i+j]=(uint8_t)(v>>(24-8*j));
    return true;
}
static sl_input sample(unsigned p,unsigned n){
    return (sl_input){(uint16_t)(n*17+p*101),(int8_t)(n%71),(int8_t)(-(int)(n%61))};
}
static void bridge(device d[2],sl_app_sender app[2],uint8_t latest[2][SL_UDP_MAX],size_t sizes[2],uint64_t now,unsigned *loss,unsigned *sent){
    for(unsigned p=0;p<2;p++)if(d[p].offered){
        if(d[p].offered==SL_APP_HEADER&&!memcmp(d[p].out,"SLA1",4)){
            sl_result r=sl_app_ack(&app[p],d[p].out,d[p].offered);assert(r==SL_OK||r==SL_STALE);
        }else{
            assert(d[p].offered<=SL_UDP_MAX);
            if(++*sent%7==0)(*loss)++;
            else{memcpy(latest[1-p],d[p].out,d[p].offered);sizes[1-p]=d[p].offered;}
        }
        d[p].offered=0;
    }
    for(unsigned p=0;p<2;p++){
        if(app[p].status==SL_APP_IDLE&&sizes[p]){
            assert(sl_app_begin(&app[p],latest[p],sizes[p])==SL_OK);sizes[p]=0;
        }
        if(!d[p].pending&&!d[p].received){
            const uint8_t *data;size_t n;
            sl_result r=sl_app_send_due(&app[p],now/1000,40,&data,&n);
            if(r==SL_OK){memcpy(d[p].rx,data,n);d[p].pending=n;}
            else assert(r==SL_WAIT);
        }
    }
}
int main(void){
    sl_stadium_runtime s[2];device d[2]={0};sl_app_sender app[2];
    uint8_t latest[2][SL_UDP_MAX];size_t sizes[2]={0};
    uint64_t now=0;unsigned loss=0,sent=0,ticks[2]={0},waits=0;
    for(unsigned p=0;p<2;p++){
        d[p].online=true;
        sl_stadium_runtime_init(&s[p]);assert(!d[p].accesses&&!s[p].started);
        assert(sl_stadium_runtime_start(&s[p],42,p,read32,write32,&d[p],0)==SL_OK);
        sl_app_sender_init(&app[p],42);
        assert(sl_stadium_runtime_poll(&s[p],sample(p,0),0)==SL_OK);
    }
    while((ticks[0]<256||ticks[1]<256)&&now<UINT64_C(20000000)){
        for(unsigned p=0;p<2;p++){
            unsigned before=d[p].accesses;sl_input pair[2];sl_cart_state old=s[p].cart.state;
            sl_result r=sl_stadium_runtime_step(&s[p],now,pair);
            assert(d[p].accesses-before<=1&&r!=SL_BAD);
            if(old==SL_CART_RX_COPY&&s[p].cart.state!=SL_CART_RX_COPY)d[p].received=0;
            if(r==SL_OK){
                for(unsigned role=0;role<2;role++){
                    sl_input want=sample(role,ticks[p]);
                    assert(pair[role].buttons==want.buttons&&pair[role].x==want.x&&pair[role].y==want.y);
                }
                ticks[p]++;
                if(ticks[p]<256)assert(sl_stadium_runtime_poll(&s[p],sample(p,ticks[p]),now)==SL_OK);
            }else waits++;
        }
        bridge(d,app,latest,sizes,now,&loss,&sent);
        now+=100;
    }
    assert(ticks[0]==256&&ticks[1]==256&&loss>0&&waits>0);
    printf("Retail cart runtime: 256 confirmed polls per role, %u omitted windows, %u wait steps, no synthetic fallback\n",loss,waits);
    assert(sl_stadium_runtime_enter_actions(&s[0])==SL_OK);
    assert(s[0].semantic_mode&&!s[0].cart.input_len&&!s[0].waiting);
    assert(sl_stadium_runtime_poll(&s[0],sample(0,0),now)==SL_BAD);
    assert(s[0].failed);
    sl_stadium_runtime_abort(&s[0]);
    assert(sl_stadium_runtime_poll(&s[1],sample(1,256),now)==SL_OK);
    assert(sl_stadium_runtime_step(&s[1],now+5000000,(sl_input[2]){{0}})==SL_BAD);
    assert(s[1].failed);
    puts("Idle, explicit start, terminal abort and finite poll timeout verified");
    return 0;
}
