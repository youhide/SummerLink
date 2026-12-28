#include "cart.h"
#include <string.h>
_Static_assert((unsigned)SL_CART_PAYLOAD<=128,"cartridge receive/transmit buffers cannot overlap");

/* Pinned SC64 bootloader ABI and cfg_translate_address BRAM window. */
enum { REG_SCR=0x1fff0000u,REG_ARG0=0x1fff0004u,REG_ARG1=0x1fff0008u,
       REG_ID=0x1fff000cu,REG_KEY=0x1fff0010u,
       RX_BUFFER=0x1ffe0000u,TX_BUFFER=0x1ffe0080u };
#define BUSY (UINT32_C(1)<<31)
#define CMD_ERROR (UINT32_C(1)<<30)
#define USB_RESET (UINT32_C(1)<<30)
#define USB_POWERSAVE (UINT32_C(1)<<29)
enum { RAW_BINARY=2, COMMAND_LIMIT_US=100000, TRANSFER_LIMIT_US=1000000, POLL_US=1000, COMMAND_POLL_US=100, TRANSFER_POLL_US=500 };
static sl_result fail(sl_cart *s,sl_cart_error e) {s->error=e;s->state=SL_CART_FAILED;return SL_BAD;}
static bool deadline(uint64_t now,uint32_t limit,uint64_t *out) {
    if(UINT64_MAX-now<limit) return false;
    *out=now+limit;return true;
}
void sl_cart_init(sl_cart *s,sl_cart_read32 rd,sl_cart_write32 wr,void *ctx,uint64_t now) {
    memset(s,0,sizeof *s);s->read=rd;s->write=wr;s->ctx=ctx;s->last_time=now;
    s->state=SL_CART_KEY0;
    if(!rd || !wr || !deadline(now,COMMAND_LIMIT_US,&s->deadline)) (void)fail(s,SL_CART_ERR_CLOCK);
}
static sl_result wr(sl_cart *s,uint32_t a,uint32_t v,sl_cart_state next) {
    if(!s->write(s->ctx,a,v)) return fail(s,SL_CART_ERR_IO);
    s->state=next;return SL_OK;
}
static sl_result cmd(sl_cart *s,uint64_t now,uint8_t id,uint32_t a,uint32_t b,sl_cart_state after) {
    if(!deadline(now,COMMAND_LIMIT_US,&s->deadline)) return fail(s,SL_CART_ERR_CLOCK);
    s->cmd=id;s->arg[0]=a;s->arg[1]=b;s->after=after;s->state=SL_CART_CMD_IDLE;return SL_OK;
}
static sl_result idle(sl_cart *s,uint64_t now) {
    s->state=SL_CART_IDLE;s->job_deadline=0;s->tx_len=0;s->offset=0;
    if(!deadline(now,POLL_US,&s->next_poll)) return fail(s,SL_CART_ERR_CLOCK);
    return SL_OK;
}
static sl_result postpone(sl_cart *s,uint64_t now,uint32_t usec) {
    if(!deadline(now,usec,&s->ready_at))return fail(s,SL_CART_ERR_CLOCK);
    return SL_WAIT;
}
static sl_result poll_again(sl_cart *s,uint64_t now,uint8_t id,sl_cart_state after) {
    sl_result r=cmd(s,now,id,0,0,after);
    return r==SL_OK?postpone(s,now,TRANSFER_POLL_US):r;
}
static bool connected(uint32_t status) {return !(status&(USB_RESET|USB_POWERSAVE));}
sl_result sl_cart_step(sl_cart *s,uint64_t now) {
    if(s->state==SL_CART_FAILED) return SL_BAD;
    if(now<s->last_time) return fail(s,SL_CART_ERR_CLOCK);
    s->last_time=now;
    if((s->state<=SL_CART_ID || s->state>=SL_CART_CMD_IDLE) && now>=s->deadline)
        return fail(s,SL_CART_ERR_TIMEOUT);
    if(s->job_deadline && now>=s->job_deadline) return fail(s,SL_CART_ERR_TIMEOUT);
    if(now<s->ready_at)return SL_WAIT;
    uint32_t v;
    switch(s->state) {
    case SL_CART_KEY0:return wr(s,REG_KEY,0,SL_CART_KEY1);
    case SL_CART_KEY1:return wr(s,REG_KEY,0x5f554e4cu,SL_CART_KEY2);
    case SL_CART_KEY2:return wr(s,REG_KEY,0x4f434b5fu,SL_CART_ID);
    case SL_CART_ID:
        if(!s->read(s->ctx,REG_ID,&v)) return fail(s,SL_CART_ERR_IO);
        if(v!=0x53437632u) return fail(s,SL_CART_ERR_ID);
        s->ident=true;return idle(s,now);
    case SL_CART_IDLE:
        if(s->rx_ready || now<s->next_poll) return SL_WAIT;
        return cmd(s,now,'u',0,0,SL_CART_STATUS_RX);
    case SL_CART_STATUS_RX:
        if(!connected(s->rsp[0])) {
            if(s->session_active) return fail(s,SL_CART_ERR_RESET);
            return idle(s,now);
        }
        if(s->rsp[0]&BUSY) return fail(s,SL_CART_ERR_PROTOCOL);
        if(s->rsp[1]) {
            if((s->rsp[0]&0xff)!=RAW_BINARY || s->rsp[1]<SL_APP_HEADER || s->rsp[1]>SL_CART_PAYLOAD)
                return fail(s,SL_CART_ERR_PROTOCOL);
            s->rx_len=s->rsp[1];s->offset=0;
            if(!deadline(now,TRANSFER_LIMIT_US,&s->job_deadline)) return fail(s,SL_CART_ERR_CLOCK);
            return cmd(s,now,'m',RX_BUFFER,(uint32_t)s->rx_len,SL_CART_RX_START);
        }
        if(s->ack_len || s->terminal_len || s->input_len) {
            if(!deadline(now,TRANSFER_LIMIT_US,&s->job_deadline)) return fail(s,SL_CART_ERR_CLOCK);
            return cmd(s,now,'U',0,0,SL_CART_TX_STATUS);
        }
        return idle(s,now);
    case SL_CART_RX_START:
        return cmd(s,now,'u',0,0,SL_CART_RX_STATUS);
    case SL_CART_RX_STATUS:
        if(!connected(s->rsp[0])) return fail(s,SL_CART_ERR_RESET);
        if(s->rsp[0]&BUSY) return poll_again(s,now,'u',SL_CART_RX_STATUS);
        s->state=SL_CART_RX_COPY;s->offset=0;return SL_OK;
    case SL_CART_RX_COPY:
        if(!s->read(s->ctx,RX_BUFFER+(uint32_t)s->offset,&v)) return fail(s,SL_CART_ERR_IO);
        for(unsigned i=0;i<4 && s->offset+i<s->rx_len;i++)
            s->rx[s->offset+i]=(uint8_t)(v>>(24-8*i));
        s->offset+=4;
        if(s->offset>=s->rx_len) {s->rx_ready=true;s->session_active=true;return idle(s,now);}
        return SL_OK;
    case SL_CART_TX_STATUS:
        if(s->rsp[0]&BUSY) return poll_again(s,now,'U',SL_CART_TX_STATUS);
        s->tx_is_ack=s->ack_len!=0;bool terminal=!s->tx_is_ack&&s->terminal_len;
        s->tx_len=s->tx_is_ack?s->ack_len:terminal?s->terminal_len:s->input_len;
        if(!s->tx_len) return idle(s,now);
        memcpy(s->tx,s->tx_is_ack?s->ack:terminal?s->terminal:s->input,s->tx_len);
        if(s->tx_is_ack)s->ack_len=0;else if(terminal)s->terminal_len=0;else s->input_len=0;
        s->offset=0;s->state=SL_CART_TX_COPY;return SL_OK;
    case SL_CART_TX_COPY:
        v=0;
        for(unsigned i=0;i<4 && s->offset+i<s->tx_len;i++) v|=(uint32_t)s->tx[s->offset+i]<<(24-8*i);
        if(!s->write(s->ctx,TX_BUFFER+(uint32_t)s->offset,v)) return fail(s,SL_CART_ERR_IO);
        s->offset+=4;
        if(s->offset>=s->tx_len)
            return cmd(s,now,'M',TX_BUFFER,((uint32_t)RAW_BINARY<<24)|(uint32_t)s->tx_len,SL_CART_TX_START);
        return SL_OK;
    case SL_CART_TX_START:
        return cmd(s,now,'U',0,0,SL_CART_TX_WAIT);
    case SL_CART_TX_WAIT:
        if(s->rsp[0]&BUSY) return poll_again(s,now,'U',SL_CART_TX_WAIT);
        return idle(s,now);
    case SL_CART_CMD_IDLE:
        if(!s->read(s->ctx,REG_SCR,&v)) return fail(s,SL_CART_ERR_IO);
        if(v&BUSY) return postpone(s,now,COMMAND_POLL_US);
        s->state=SL_CART_CMD_ARG0;return SL_OK;
    case SL_CART_CMD_ARG0:return wr(s,REG_ARG0,s->arg[0],SL_CART_CMD_ARG1);
    case SL_CART_CMD_ARG1:return wr(s,REG_ARG1,s->arg[1],SL_CART_CMD_ISSUE);
    case SL_CART_CMD_ISSUE:return wr(s,REG_SCR,s->cmd,SL_CART_CMD_WAIT);
    case SL_CART_CMD_WAIT:
        if(!s->read(s->ctx,REG_SCR,&v)) return fail(s,SL_CART_ERR_IO);
        if(v&BUSY) return postpone(s,now,COMMAND_POLL_US);
        if(v&CMD_ERROR) return fail(s,SL_CART_ERR_PROTOCOL);
        s->state=SL_CART_CMD_RSP0;return SL_OK;
    case SL_CART_CMD_RSP0:
        if(!s->read(s->ctx,REG_ARG0,&s->rsp[0])) return fail(s,SL_CART_ERR_IO);
        s->state=SL_CART_CMD_RSP1;return SL_OK;
    case SL_CART_CMD_RSP1:
        if(!s->read(s->ctx,REG_ARG1,&s->rsp[1])) return fail(s,SL_CART_ERR_IO);
        s->state=s->after;return SL_OK;
    default:return fail(s,SL_CART_ERR_PROTOCOL);
    }
}
sl_result sl_cart_queue_ack(sl_cart *s,const uint8_t *p,size_t n) {
    if(s->state==SL_CART_FAILED || n!=SL_APP_HEADER || memcmp(p,"SLA1",4) || p[16]!=2 || p[17]!=0)
        return SL_BAD;
    if(s->ack_len) {
        if(!memcmp(s->ack,p,n)) return SL_OK;
        return SL_WAIT;
    }
    memcpy(s->ack,p,n);s->ack_len=n;return SL_OK;
}
sl_result sl_cart_queue_phase(sl_cart *s,const uint8_t *p,size_t n){
    sl_phase message;
    if(s->state==SL_CART_FAILED||!sl_phase_decode(p,n,&message))return SL_BAD;
    if(s->terminal_len)return memcmp(s->terminal,p,n)?SL_WAIT:SL_OK;
    memcpy(s->terminal,p,n);s->terminal_len=n;return SL_OK;
}
sl_result sl_cart_queue_action(sl_cart *s,const uint8_t *p,size_t n) {
    sl_action message;
    if(s->state==SL_CART_FAILED||!sl_action_decode(p,n,&message))return SL_BAD;
    if(s->terminal_len)return memcmp(s->terminal,p,n)?SL_WAIT:SL_OK;
    memcpy(s->terminal,p,n);s->terminal_len=n;return SL_OK;
}
sl_result sl_cart_queue_terminal(sl_cart *s,const uint8_t *p,size_t n) {
    sl_terminal message;
    if(s->state==SL_CART_FAILED||!sl_terminal_decode(p,n,&message))return SL_BAD;
    if(s->terminal_len)return memcmp(s->terminal,p,n)?SL_WAIT:SL_OK;
    memcpy(s->terminal,p,n);s->terminal_len=n;return SL_OK;
}
sl_result sl_cart_queue_input(sl_cart *s,const uint8_t *p,size_t n) {
    if(s->state==SL_CART_FAILED || n<SL_INPUT_HEADER || n>SL_UDP_MAX || memcmp(p,SL_INPUT_MAGIC,4)) return SL_BAD;
    memcpy(s->input,p,n);s->input_len=n;return SL_OK;
}
sl_result sl_cart_take(sl_cart *s,uint8_t out[SL_CART_PAYLOAD],size_t *len) {
    if(s->state==SL_CART_FAILED) return SL_BAD;
    if(!s->rx_ready) return SL_WAIT;
    memcpy(out,s->rx,s->rx_len);*len=s->rx_len;s->rx_ready=false;return SL_OK;
}
