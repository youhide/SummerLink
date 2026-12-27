#include "session.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static unsigned transfers, stale, applied, duplicates, lost_data, lost_ack;
static void check_op(sl_hs_op op,sl_hs_state state) {
    assert(op.index==1);
    switch(state) {
    case SL_HS_DTR_HIGH: assert(op.request_type==0x40 && op.request==1 && op.value==0x0101); break;
    case SL_HS_DTR_LOW: assert(op.request_type==0x40 && op.request==1 && op.value==0x0100); break;
    case SL_HS_WAIT_HIGH: case SL_HS_WAIT_LOW:
        assert(op.request_type==0xc0 && op.request==5 && op.length==2); break;
    case SL_HS_PURGE_RX: assert(op.request_type==0x40 && !op.request && op.value==1); break;
    case SL_HS_PURGE_TX: assert(op.request_type==0x40 && !op.request && op.value==2); break;
    case SL_HS_LOCAL_PURGE: assert(op.local_purge); break;
    default: assert(false);
    }
}
static void handshake(void) {
    sl_handshake s; sl_hs_init(&s);
    uint64_t now=0;
    sl_stream stream; sl_reset(&stream);
    for(unsigned cycle=0;cycle<128;cycle++) {
        sl_timeout(&stream);
        assert(sl_hs_start(&s,1,now,100)==SL_OK);
        assert(sl_hs_enable_stream(&s,&stream)==SL_BAD && stream.poisoned);
        unsigned high_wait=cycle%8,low_wait=cycle%5;
        while(s.state!=SL_HS_READY) {
            sl_hs_op op; assert(sl_hs_next(&s,now,&op)==SL_OK);
            sl_hs_state state=s.state; check_op(op,state); transfers++;
            assert(sl_hs_next(&s,now,&(sl_hs_op){0})==SL_WAIT);
            assert(sl_hs_complete(&s,op.token-1,now,true,NULL,0)==SL_STALE); stale++;
            uint8_t status[2]={0,0x60};
            if (state==SL_HS_WAIT_HIGH || state==SL_HS_WAIT_LOW) {
                if(state==SL_HS_WAIT_HIGH) { if(high_wait) --high_wait; else status[0]=0x20; }
                else if(low_wait) { --low_wait; status[0]=0x20; }
                assert(sl_hs_complete(&s,op.token,now,true,status,2)==SL_OK);
            } else assert(sl_hs_complete(&s,op.token,now,true,NULL,0)==SL_OK);
            assert(sl_hs_complete(&s,op.token,now,true,NULL,0)==SL_STALE); stale++;
            now+=2;
        }
        assert(sl_hs_next(&s,now,&(sl_hs_op){0})==SL_WAIT);
        assert(sl_hs_enable_stream(&s,&stream)==SL_OK && !stream.poisoned);
        uint8_t query[12]; assert(sl_query(&stream,'v',query)==SL_OK);
        assert(sl_hs_enable_stream(&s,&stream)==SL_BAD && stream.active);
        sl_hs_disconnect(&s);
    }
    /* Disconnect while operation outstanding and ignore old callback after restart. */
    sl_hs_op old, current;
    assert(sl_hs_start(&s,1,now,20)==SL_OK);
    assert(sl_hs_next(&s,now,&old)==SL_OK);
    sl_hs_disconnect(&s);
    assert(sl_hs_start(&s,1,now,20)==SL_OK);
    assert(sl_hs_next(&s,now,&current)==SL_OK && current.token!=old.token);
    assert(sl_hs_complete(&s,old.token,now,true,NULL,0)==SL_STALE);
    assert(sl_hs_complete(&s,current.token,now,true,NULL,0)==SL_OK);
    assert(sl_hs_next(&s,now,&current)==SL_OK);
    assert(sl_hs_complete(&s,current.token,now,true,(uint8_t[]){0x20},1)==SL_BAD);
    assert(s.state==SL_HS_FAILED);
    assert(sl_hs_start(&s,1,now,10)==SL_OK);
    assert(sl_hs_next(&s,now,&current)==SL_OK);
    assert(sl_hs_complete(&s,current.token,now+10,true,NULL,0)==SL_BAD);
    assert(sl_hs_start(&s,1,now,10)==SL_OK);
    assert(sl_hs_next(&s,now,&current)==SL_OK);
    assert(sl_hs_complete(&s,current.token,now,false,NULL,0)==SL_BAD);
    assert(sl_hs_start(&s,1,now,10)==SL_OK);
    assert(sl_hs_next(&s,now,&current)==SL_OK);
    assert(sl_hs_complete(&s,current.token,now,true,NULL,0)==SL_OK);
    assert(sl_hs_next(&s,now,&current)==SL_OK);
    assert(sl_hs_complete(&s,current.token,now,true,(uint8_t[]){0,0x60},2)==SL_OK);
    assert(sl_hs_next(&s,now,&current)==SL_WAIT);
    assert(sl_hs_next(&s,now+10,&current)==SL_BAD);
    printf("Handshake cycles: 128; mock control/local operations: %u; stale completions ignored: %u\n",transfers,stale);
}
static bool commit(void *ctx,const uint8_t *p,size_t n) {
    unsigned *next=ctx;
    assert(n==4 && p[0]==(uint8_t)*next && p[1]==(uint8_t)(*next>>8));
    ++*next; ++applied; return true;
}
static bool reject(void *ctx,const uint8_t *p,size_t n) {
    (void)ctx; (void)p; (void)n; return false;
}
static void message(void) {
    sl_app_sender tx; sl_app_receiver rx;
    sl_app_sender_init(&tx,123); sl_app_receiver_init(&rx,123);
    unsigned expected=0; uint64_t now=0; const uint8_t *wire; size_t n; uint8_t ack[SL_APP_HEADER];
    for(unsigned i=0;i<4096;i++) {
        uint8_t payload[]={ (uint8_t)i,(uint8_t)(i>>8),4,8 };
        assert(sl_app_begin(&tx,payload,4)==SL_OK);
        assert(sl_app_begin(&tx,payload,4)==SL_WAIT);
        assert(sl_app_send_due(&tx,now,5,&wire,&n)==SL_OK);
        assert(sl_app_send_due(&tx,now+1,5,&wire,&n)==SL_WAIT);
        if(i%3==0) {
            lost_data++; now+=5;
            assert(sl_app_send_due(&tx,now,5,&wire,&n)==SL_OK);
        }
        assert(sl_app_receive(&rx,wire,n,commit,&expected,ack)==SL_OK);
        if(i%2==0) {
            lost_ack++; now+=5;
            assert(sl_app_send_due(&tx,now,5,&wire,&n)==SL_OK);
            assert(sl_app_receive(&rx,wire,n,commit,&expected,ack)==SL_OK); duplicates++;
        }
        assert(sl_app_ack(&tx,ack,sizeof ack)==SL_OK);
        assert(sl_app_ack(&tx,ack,sizeof ack)==SL_STALE);
        now+=1;
    }
    assert(applied==4096 && expected==4096 && tx.sequence==rx.next);
    /* Last message committed but every acknowledgement is lost. */
    uint8_t payload[]={0,16,4,8};
    assert(sl_app_begin(&tx,payload,4)==SL_OK);
    for(unsigned i=0;i<SL_APP_TRIES;i++) {
        assert(sl_app_send_due(&tx,now,5,&wire,&n)==SL_OK);
        assert(sl_app_receive(&rx,wire,n,commit,&expected,ack)==SL_OK); now+=5;
    }
    assert(sl_app_send_due(&tx,now,5,&wire,&n)==SL_BAD && tx.status==SL_APP_UNCERTAIN);
    assert(expected==4097 && applied==4097);
    assert(sl_app_ack(&tx,ack,sizeof ack)==SL_STALE);
    assert(sl_app_begin(&tx,payload,4)==SL_WAIT);
    /* Fresh session must be explicit; replayed data and ACK from old session rejected. */
    uint8_t old[SL_APP_WIRE]; memcpy(old,wire,n);
    sl_app_sender_init(&tx,124); sl_app_receiver_init(&rx,124);
    assert(sl_app_receive(&rx,old,n,commit,&expected,ack)==SL_STALE);
    assert(sl_app_ack(&tx,ack,sizeof ack)==SL_STALE);
    uint8_t one[]={1}; assert(sl_app_begin(&tx,one,1)==SL_OK);
    assert(sl_app_send_due(&tx,now,5,&wire,&n)==SL_OK);
    assert(sl_app_receive(&rx,wire,n,reject,NULL,ack)==SL_BAD && rx.failed);
    sl_app_disconnect(&tx); assert(tx.status==SL_APP_UNCERTAIN);
    sl_app_sender_init(&tx,125); sl_app_receiver_init(&rx,125);
    expected=0; payload[0]=payload[1]=0;
    assert(sl_app_begin(&tx,payload,4)==SL_OK);
    assert(sl_app_send_due(&tx,now,5,&wire,&n)==SL_OK);
    assert(sl_app_receive(&rx,wire,n,commit,&expected,ack)==SL_OK);
    memcpy(old,wire,n); old[n-1]^=1;
    assert(sl_app_receive(&rx,old,n,commit,&expected,ack)==SL_CONFLICT && rx.failed);
    assert(expected==1);
    printf("Messages confirmed: 4096; omitted data: %u; omitted ACK: %u; duplicate deliveries suppressed: %u\n",lost_data,lost_ack,duplicates);
    printf("Retry-exhaustion test: one receiver commit, sender uncertain; disconnect and conflicting replay fail closed\n");
}
int main(void) { handshake(); message(); puts("PASS"); return 0; }
