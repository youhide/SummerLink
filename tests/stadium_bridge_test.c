#include "stadium_bridge.h"
#include "crypto_openssl.h"
#ifdef SL_TEST_MBEDTLS
#include "crypto_mbedtls.h"
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void both_auth(sl_auth a[2]){
    uint8_t secret[32],nonce[2][16];memset(secret,0x42,32);secret[0]=1;
    memset(nonce[0],1,16);memset(nonce[1],2,16);
    for(unsigned i=0;i<2;i++){
        const sl_crypto *crypto=&sl_test_openssl;
#ifdef SL_TEST_MBEDTLS
        if(i)crypto=&sl_mbedtls_crypto;
#endif
        assert(sl_auth_init(&a[i],crypto,42,i,secret,nonce[i],0)==SL_OK);
    }
    uint8_t wire[SL_AUTH_MAX],data[SL_UDP_MAX];size_t n,m;
    for(uint64_t now=0;now<1000;now+=10){
        for(unsigned i=0;i<2;i++){
            sl_result r=sl_auth_control(&a[i],now,wire,&n);
            if(r==SL_OK){r=sl_auth_receive(&a[1-i],now,wire,n,data,&m);assert(r==SL_WAIT||r==SL_STALE);}
            else assert(r==SL_WAIT);
        }
    }
    assert(a[0].established&&a[1].established);
}
static void phase(sl_stadium_bridge *s,unsigned role,unsigned frontier,uint64_t now){
    uint8_t wire[SL_PHASE_SIZE];sl_phase p={42,frontier,(uint8_t)role};
    assert(sl_phase_encode(wire,&p));assert(sl_stadium_bridge_local(s,wire,sizeof wire,now)==SL_OK);
}
static unsigned sent,dropped;
static void pump(sl_stadium_bridge s[2],sl_auth a[2],uint64_t now,bool loss){
    uint8_t wire[SL_STADIUM_WIRE_MAX];size_t n;
    for(unsigned i=0;i<2;i++){
        sl_result r=sl_stadium_bridge_tick(&s[i],&a[i],now,wire,&n);
        assert(r!=SL_BAD);
        if(r!=SL_OK)continue;
        if(loss&&++sent%5==0){dropped++;continue;}
        r=sl_stadium_bridge_receive(&s[1-i],&a[1-i],wire,n,now);
        assert(r==SL_OK||r==SL_STALE);
        /* Tampering/replay does not update accepted peer state. */
        uint64_t last=s[1-i].last_heartbeat;wire[n-1]^=1;
        assert(sl_stadium_bridge_receive(&s[1-i],&a[1-i],wire,n,now)==SL_STALE);
        wire[n-1]^=1;
        assert(sl_stadium_bridge_receive(&s[1-i],&a[1-i],wire,n,now)==SL_STALE);
        assert(s[1-i].last_heartbeat==last);
    }
}
static void negative(void){
    sl_auth a[2];both_auth(a);
    sl_stadium_bridge s[2];uint8_t p[SL_STADIUM_WIRE_MAX],out[SL_ACTION_SIZE];size_t n;
    for(unsigned i=0;i<2;i++)assert(sl_stadium_bridge_init(&s[i],42,i,1000)==SL_OK);
    phase(&s[0],0,1814,1000);phase(&s[1],1,1815,1000);
    assert(sl_stadium_bridge_tick(&s[0],&a[0],1000,p,&n)==SL_OK);
    assert(sl_stadium_bridge_receive(&s[1],&a[1],p,n,1000)==SL_BAD&&s[1].failed);
    for(unsigned i=0;i<2;i++){assert(sl_stadium_bridge_init(&s[i],42,i,1000)==SL_OK);phase(&s[i],i,1814,1000);}
    pump(s,a,1000,false);
    sl_action a0={42,123,1,0,3,SL_ACTION_MOVE,2},a1={42,124,1,1,3,SL_ACTION_MOVE,2};
    assert(sl_action_encode(out,&a0)&&sl_stadium_bridge_local(&s[0],out,sizeof out,1001)==SL_OK);
    assert(sl_action_encode(out,&a1)&&sl_stadium_bridge_local(&s[1],out,sizeof out,1001)==SL_OK);
    assert(sl_stadium_bridge_tick(&s[0],&a[0],1002,p,&n)==SL_OK);
    assert(sl_stadium_bridge_receive(&s[1],&a[1],p,n,1002)==SL_BAD&&s[1].failed);
    assert(sl_stadium_bridge_delivery(&s[1],out,&n)==SL_BAD);
    for(unsigned i=0;i<2;i++){assert(sl_stadium_bridge_init(&s[i],42,i,1000)==SL_OK);phase(&s[i],i,1814,1000);}
    pump(s,a,1000,false);
    for(unsigned i=0;i<2;i++){
        sl_terminal t={42,123+i,1814,SL_TERMINAL_OUTCOME,(uint8_t)i,2};
        assert(sl_terminal_encode(out,&t)&&sl_stadium_bridge_local(&s[i],out,sizeof out,1001)==SL_OK);
        t.type=SL_TERMINAL_END;assert(sl_terminal_encode(out,&t)&&sl_stadium_bridge_local(&s[i],out,sizeof out,1001)==SL_OK);
    }
    assert(sl_stadium_bridge_tick(&s[0],&a[0],1002,p,&n)==SL_OK);
    assert(sl_stadium_bridge_receive(&s[1],&a[1],p,n,1002)==SL_BAD&&s[1].failed);
    assert(sl_stadium_bridge_delivery(&s[1],out,&n)==SL_BAD);
    puts("Signed phase-frontier, action prestate and terminal-outcome conflicts rejected without delivery");
}
static void final_ack_overtake(void){
    sl_auth a[2];both_auth(a);sl_stadium_bridge s[2];
    uint8_t wire[SL_STADIUM_WIRE_MAX],out[SL_ACTION_SIZE];size_t n;
    for(unsigned i=0;i<2;i++){assert(sl_stadium_bridge_init(&s[i],42,i,1000)==SL_OK);phase(&s[i],i,1814,1000);}
    pump(s,a,1000,false);
    for(unsigned i=0;i<2;i++){
        sl_action x={42,123,1,(uint8_t)i,3,SL_ACTION_MOVE,(uint8_t)i};
        assert(sl_action_encode(out,&x)&&sl_stadium_bridge_local(&s[i],out,sizeof out,1001)==SL_OK);
    }
    assert(sl_stadium_bridge_tick(&s[0],&a[0],1002,wire,&n)==SL_OK&&!memcmp(wire,"SAX1",4)&&!wire[5]);
    assert(sl_stadium_bridge_receive(&s[1],&a[1],wire,n,1002)==SL_OK);
    assert(sl_stadium_bridge_tick(&s[1],&a[1],1002,wire,&n)==SL_OK&&wire[5]);
    assert(sl_stadium_bridge_receive(&s[0],&a[0],wire,n,1002)==SL_OK);
    assert(sl_stadium_bridge_delivery(&s[0],out,&n)==SL_OK);
    sl_stadium_bridge_delivered(&s[0]);
    assert(sl_stadium_bridge_delivery(&s[1],out,&n)==SL_WAIT);
    sl_terminal t={42,999,1814,SL_TERMINAL_OUTCOME,0,2};
    assert(sl_terminal_encode(out,&t)&&sl_stadium_bridge_local(&s[0],out,sizeof out,1003)==SL_OK);
    t.type=SL_TERMINAL_END;
    assert(sl_terminal_encode(out,&t)&&sl_stadium_bridge_local(&s[0],out,sizeof out,1003)==SL_OK);
    assert(sl_stadium_bridge_tick(&s[0],&a[0],1003,wire,&n)==SL_OK&&!memcmp(wire,"SLT2",4));
    assert(sl_stadium_bridge_receive(&s[1],&a[1],wire,n,1003)==SL_OK&&s[1].peer_decision==1);
    assert(sl_stadium_bridge_delivery(&s[1],out,&n)==SL_WAIT);
    assert(sl_stadium_bridge_tick(&s[0],&a[0],1004,wire,&n)==SL_OK&&!memcmp(wire,"SAX1",4)&&wire[5]);
    assert(sl_stadium_bridge_receive(&s[1],&a[1],wire,n,1004)==SL_OK);
    assert(sl_stadium_bridge_delivery(&s[1],out,&n)==SL_OK);
    sl_stadium_bridge_delivered(&s[1]);
    t.role=1;t.type=SL_TERMINAL_OUTCOME;
    assert(sl_terminal_encode(out,&t)&&sl_stadium_bridge_local(&s[1],out,sizeof out,1005)==SL_OK);
    t.type=SL_TERMINAL_END;
    assert(sl_terminal_encode(out,&t)&&sl_stadium_bridge_local(&s[1],out,sizeof out,1005)==SL_OK);
    for(uint64_t now=1010;now<2000;now+=10){
        pump(s,a,now,false);
        for(unsigned i=0;i<2;i++)if(!s[i].end_delivered&&sl_stadium_bridge_delivery(&s[i],out,&n)==SL_OK){
            sl_terminal x;assert(sl_terminal_decode(out,n,&x)&&x.type==SL_TERMINAL_CONFIRM);
            sl_stadium_bridge_delivered(&s[i]);
        }
    }
    assert(s[0].end_delivered&&s[1].end_delivered&&s[0].next==2&&s[1].next==2);
    puts("Terminal overtaking final ACK preserves exactly the last offered semantic decision without permitting a later one");
}
int main(void){
    negative();final_ack_overtake();
    sl_auth a[2];both_auth(a);
    sl_stadium_bridge s[2];for(unsigned i=0;i<2;i++)assert(sl_stadium_bridge_init(&s[i],42,i,1000)==SL_OK);
    uint64_t now=1000;phase(&s[0],0,1814,now);
    for(;now<2000;now+=10)pump(s,a,now,true);
    phase(&s[1],1,1814,now);
    /* Human deliberation can exceed both raw progress and input timeouts. */
    for(;now<32000;now+=10)pump(s,a,now,true);
    for(unsigned decision=1;decision<=32;decision++){
        uint8_t mask=(uint8_t)(decision%3==0?2:3);
        bool done[2]={false,false},offered[2]={false,false};
        uint64_t start=now;
        for(;now<start+3000;now+=10){
            for(unsigned i=0;i<2;i++)if(!offered[i]&&now>=start+i*250){
                sl_action x={42,1000+decision,decision,(uint8_t)i,mask,SL_ACTION_MOVE,(uint8_t)(i+1)};
                if(!(mask&(1u<<i))){x.kind=SL_ACTION_PASS;x.slot=0;}
                else if(mask==2){x.kind=SL_ACTION_SWITCH;x.slot=3;}
                uint8_t p[SL_ACTION_SIZE];assert(sl_action_encode(p,&x));
                assert(sl_stadium_bridge_local(&s[i],p,sizeof p,now)==SL_OK);offered[i]=true;
            }
            pump(s,a,now,true);
            for(unsigned i=0;i<2;i++)if(!done[i]){
                uint8_t p[SL_ACTION_SIZE];size_t n;sl_result r=sl_stadium_bridge_delivery(&s[i],p,&n);assert(r!=SL_BAD);
                if(r==SL_OK){
                    sl_action x;assert(sl_action_decode(p,n,&x)&&x.role==1-i&&x.decision==decision&&x.mask==mask);
                    sl_stadium_bridge_delivered(&s[i]);done[i]=true;
                }
            }
            if(done[0]&&done[1])break;
        }
        assert(done[0]&&done[1]);
    }
    for(unsigned i=0;i<2;i++){
        sl_terminal t={42,123456,1814,SL_TERMINAL_OUTCOME,(uint8_t)i,2};uint8_t p[SL_TERMINAL_SIZE];
        assert(sl_terminal_encode(p,&t)&&sl_stadium_bridge_local(&s[i],p,sizeof p,now)==SL_OK);
        t.type=SL_TERMINAL_END;assert(sl_terminal_encode(p,&t)&&sl_stadium_bridge_local(&s[i],p,sizeof p,now)==SL_OK);
    }
    bool done[2]={false,false};uint64_t deadline=now+3000;
    for(;now<deadline;now+=10){
        pump(s,a,now,true);
        for(unsigned i=0;i<2;i++)if(!done[i]){
            uint8_t p[SL_TERMINAL_SIZE];size_t n;sl_result r=sl_stadium_bridge_delivery(&s[i],p,&n);assert(r!=SL_BAD);
            if(r==SL_OK){
                sl_terminal t;assert(sl_terminal_decode(p,n,&t)&&t.role==1-i&&t.type==SL_TERMINAL_CONFIRM&&t.digest==123456);
                sl_stadium_bridge_delivered(&s[i]);done[i]=true;
            }
        }
        if(done[0]&&done[1])break;
    }
    assert(done[0]&&done[1]&&dropped);
    assert(sl_stadium_bridge_expired(&s[0],now+5001));
    printf("Retail bridge: 32 authenticated semantic pairs, forced replacement, 30s human wait, %u dropped datagrams, mutual terminal confirmation and heartbeat timeout passed\n",dropped);
}
