#include "cart.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
enum { SCR=0x1fff0000,ARG0=0x1fff0004,ARG1=0x1fff0008,ID=0x1fff000c,
       KEY=0x1fff0010,RX=0x1ffe0000,TX=0x1ffe0080 };
#define BUSY (UINT32_C(1)<<31)
#define POWER (UINT32_C(1)<<29)
typedef struct {
    unsigned calls,commands,keys,cmd_busy,rx_busy,tx_busy,writes;
    uint32_t arg[2],rsp[2];
    uint8_t receive[SL_CART_PAYLOAD],bram[84],sent[4][SL_CART_PAYLOAD];
    size_t pending,received_len,sent_len[4];
    bool connected,stuck,force_error,bad_id,reset_rx,stuck_tx,io_fail;
} fake;
static bool rd(void *ctx,uint32_t addr,uint32_t *out) {
    fake *f=ctx;++f->calls;if(f->io_fail)return false;uint32_t v=0;
    if(addr==ID) v=f->bad_id?0:0x53437632u;
    else if(addr==SCR) {
        if(f->stuck || f->cmd_busy) {if(f->cmd_busy)--f->cmd_busy;v=BUSY;}
        else v=f->force_error?UINT32_C(1)<<30:0;
    } else if(addr==ARG0 || addr==ARG1) v=f->rsp[(addr-ARG0)/4];
    else {
        assert(addr>=RX && addr<RX+84 && !(addr&3));
        size_t off=addr-RX;
        for(unsigned i=0;i<4 && off+i<f->received_len;i++) v|=(uint32_t)f->receive[off+i]<<(24-8*i);
    }
    *out=v;return true;
}
static bool wr(void *ctx,uint32_t addr,uint32_t v) {
    fake *f=ctx;++f->calls;if(f->io_fail)return false;
    if(addr==KEY) {
        const uint32_t key[]={0,0x5f554e4c,0x4f434b5f};
        assert(f->keys<3 && v==key[f->keys++]);
    } else if(addr==ARG0 || addr==ARG1) f->arg[(addr-ARG0)/4]=v;
    else if(addr==SCR) {
        ++f->commands;f->cmd_busy=2;f->rsp[0]=f->rsp[1]=0;
        switch(v) {
        case 'u':
            assert(!f->arg[0] && !f->arg[1]);
            if(!f->connected || (f->reset_rx && f->rx_busy)) f->rsp[0]=POWER;
            else if(f->rx_busy) {
                --f->rx_busy;f->rsp[0]=BUSY;
            } else if(f->pending) {
                f->rsp[0]=2;f->rsp[1]=(uint32_t)f->pending;
            }
            break;
        case 'm':
            assert(f->arg[0]==RX && f->arg[1]==f->pending && f->pending<=SL_CART_PAYLOAD);
            f->received_len=f->pending;f->pending=0;f->rx_busy=2;break;
        case 'U':
            assert(!f->arg[0] && !f->arg[1]);
            if(f->tx_busy) {if(!f->stuck_tx)--f->tx_busy;f->rsp[0]=BUSY;}
            break;
        case 'M': {
            size_t len=f->arg[1]&0xffffff;
            assert(f->arg[0]==TX && (f->arg[1]>>24)==2 && len<=SL_CART_PAYLOAD && !f->tx_busy && f->writes<4);
            memcpy(f->sent[f->writes],f->bram,len);f->sent_len[f->writes++]=len;f->tx_busy=3;break;
        }
        default:assert(false);
        }
    } else {
        assert(addr>=TX && addr<TX+84 && !(addr&3) && !f->tx_busy);
        size_t off=addr-TX;
        for(unsigned i=0;i<4;i++)f->bram[off+i]=(uint8_t)(v>>(24-8*i));
    }
    return true;
}
static sl_result step(sl_cart *s,fake *f,uint64_t *now) {
    unsigned before=f->calls;sl_result r=sl_cart_step(s,*now);
    assert(f->calls-before<=1);*now+=50;return r;
}
static void until_idle(sl_cart *s,fake *f,uint64_t *now,unsigned limit) {
    for(unsigned i=0;i<limit;i++)assert(step(s,f,now)!=SL_BAD);
}
static void transport(void) {
    sl_cart s;fake f={0};uint64_t now=0;
    sl_cart_init(&s,rd,wr,&f,now);
    uint8_t input[SL_UDP_MAX];sl_input samples[2]={{1,2,3},{4,5,6}};
    size_t n=sl_encode(input,42,0,0,samples,2);
    assert(sl_cart_queue_input(&s,input,n)==SL_OK);
    until_idle(&s,&f,&now,100);assert(f.keys==3 && f.writes==0 && s.ident);
    f.connected=true;
    sl_app_sender sender;sl_app_receiver receiver;sl_app_sender_init(&sender,42);sl_app_receiver_init(&receiver,42);
    uint8_t payload[64];for(unsigned i=0;i<sizeof payload;i++)payload[i]=(uint8_t)i;
    assert(sl_app_begin(&sender,payload,sizeof payload)==SL_OK);
    const uint8_t *wire;size_t len;assert(sl_app_send_due(&sender,0,100,&wire,&len)==SL_OK);
    memcpy(f.receive,wire,len);f.pending=len;
    unsigned loops=0;
    while(!s.rx_ready && loops++<1000)assert(step(&s,&f,&now)!=SL_BAD);
    assert(s.rx_ready && f.writes==0);
    uint8_t received[SL_CART_PAYLOAD];size_t got;
    assert(sl_cart_take(&s,received,&got)==SL_OK && got==len && !memcmp(received,wire,len));
    uint8_t ack[SL_APP_HEADER]={'S','L','A','1',0,0,0,0,0,0,0,42,0,0,0,0,2,0};
    assert(sl_cart_queue_ack(&s,ack,sizeof ack)==SL_OK);
    assert(sl_cart_queue_input(&s,input,n)==SL_OK);
    until_idle(&s,&f,&now,500);
    assert(f.writes==2 && f.sent_len[0]==sizeof ack && !memcmp(f.sent[0],ack,sizeof ack));
    assert(f.sent_len[1]==n && !memcmp(f.sent[1],input,n));
    assert(s.session_active && !s.ack_len && !s.input_len);
    printf("SC64 cooperative word operations: %u; commands: %u; max one operation per step; ACK priority verified\n",f.calls,f.commands);
    f.connected=false;loops=0;
    while(s.state!=SL_CART_FAILED && loops++<200) (void)step(&s,&f,&now);
    assert(s.error==SL_CART_ERR_RESET);
}
static void queue_priority(void) {
    sl_cart s;fake f={.connected=true};uint64_t now=0;
    sl_cart_init(&s,rd,wr,&f,now);
    uint8_t first[SL_UDP_MAX],middle[SL_UDP_MAX],last[SL_UDP_MAX];
    sl_input in={1,2,3};size_t n=sl_encode(first,42,0,0,&in,1);
    assert(sl_cart_queue_input(&s,first,n)==SL_OK);
    while(!f.writes)assert(step(&s,&f,&now)!=SL_BAD);
    assert(f.tx_busy && s.tx_len==n);
    in.buttons=2;assert(sl_encode(middle,42,0,1,&in,1)==n);
    in.buttons=3;assert(sl_encode(last,42,0,2,&in,1)==n);
    assert(sl_cart_queue_input(&s,middle,n)==SL_OK);
    assert(sl_cart_queue_input(&s,last,n)==SL_OK);
    uint8_t ack[SL_APP_HEADER]={'S','L','A','1',0,0,0,0,0,0,0,42,0,0,0,0,2,0};
    assert(sl_cart_queue_ack(&s,ack,sizeof ack)==SL_OK);
    until_idle(&s,&f,&now,1000);
    assert(f.writes==3 && !memcmp(f.sent[0],first,n) &&
           !memcmp(f.sent[1],ack,sizeof ack) && !memcmp(f.sent[2],last,n));
    puts("Active transmit immutable; ACK ahead of newest queued input");
}
static void failures(void) {
    sl_cart s;uint64_t now=0;fake f={.connected=true,.stuck=true};
    sl_cart_init(&s,rd,wr,&f,now);
    while(s.state!=SL_CART_FAILED) (void)step(&s,&f,&now);
    assert(s.error==SL_CART_ERR_TIMEOUT);
    f=(fake){.connected=true,.force_error=true};now=0;sl_cart_init(&s,rd,wr,&f,now);
    while(s.state!=SL_CART_FAILED) (void)step(&s,&f,&now);
    assert(s.error==SL_CART_ERR_PROTOCOL);
    f=(fake){.connected=true,.pending=SL_CART_PAYLOAD+1};now=0;sl_cart_init(&s,rd,wr,&f,now);
    while(s.state!=SL_CART_FAILED) (void)step(&s,&f,&now);
    assert(s.error==SL_CART_ERR_PROTOCOL && !f.received_len);
    f=(fake){.connected=true,.bad_id=true};now=0;sl_cart_init(&s,rd,wr,&f,now);
    while(s.state!=SL_CART_FAILED) (void)step(&s,&f,&now);
    assert(s.error==SL_CART_ERR_ID && !f.commands);
    f=(fake){.connected=true,.pending=18,.reset_rx=true};now=0;sl_cart_init(&s,rd,wr,&f,now);
    while(s.state!=SL_CART_FAILED) (void)step(&s,&f,&now);
    assert(s.error==SL_CART_ERR_RESET && !s.rx_ready);
    f=(fake){0};now=100;sl_cart_init(&s,rd,wr,&f,now);
    assert(sl_cart_step(&s,99)==SL_BAD && s.error==SL_CART_ERR_CLOCK);
    f=(fake){.connected=true,.stuck_tx=true};now=0;sl_cart_init(&s,rd,wr,&f,now);
    uint8_t packet[SL_UDP_MAX];size_t len=sl_encode(packet,42,0,0,(sl_input[]){{0}},1);
    assert(sl_cart_queue_input(&s,packet,len)==SL_OK);
    while(s.state!=SL_CART_FAILED)(void)step(&s,&f,&now);
    assert(s.error==SL_CART_ERR_TIMEOUT && f.writes==1);
    f=(fake){.io_fail=true};now=0;sl_cart_init(&s,rd,wr,&f,now);
    assert(step(&s,&f,&now)==SL_BAD && s.error==SL_CART_ERR_IO);
    puts("Stuck command/transfer, I/O error, oversized message, wrong identity, reset during receive, monotonic clock failure verified");
}
int main(void) {transport();queue_priority();failures();puts("PASS");return 0;}
