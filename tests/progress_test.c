#include "game.h"
#include "lan.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { TICKS=256 };
static const uint64_t sid=0x1020304050607080ULL;
static sl_input sample(unsigned player,uint32_t frame) {
    return (sl_input){(uint16_t)(frame*13+player*19),(int8_t)(frame%73),(int8_t)(-(int)(frame%71))};
}
static sl_result offer(sl_game *game,sl_app_sender *sender,const uint8_t *p,size_t n,uint64_t now) {
    const uint8_t *wire;size_t len;uint8_t ack[SL_APP_HEADER];
    assert(sl_app_begin(sender,p,n)==SL_OK);
    assert(sl_app_send_due(sender,now,100,&wire,&len)==SL_OK);
    sl_result r=sl_game_remote(game,wire,len,ack);
    if(r==SL_OK)assert(sl_app_ack(sender,ack,sizeof ack)==SL_OK);
    return r;
}
static void asymmetry(void) {
    sl_game game[2];sl_lan lan[2];sl_app_sender sender[2];
    uint64_t digest[2]={0};unsigned outage=0,stalls=0,backpressure=0;
    for(unsigned p=0;p<2;p++){
        assert(sl_game_init(&game[p],sid,p)==SL_OK);
        assert(sl_lan_init(&lan[p],sid,p,0)==SL_OK);sl_app_sender_init(&sender[p],sid);
    }
    for(uint64_t round=0;round<4000;round++) {
        uint64_t now=round*10;
        for(unsigned p=0;p<2;p++){
            uint32_t f=game[p].has_input?game[p].captured+1:0;
            sl_result r=sl_game_capture_next(&game[p],sample(p,f));
            if(r==SL_WAIT)backpressure++;else assert(r==SL_OK);
            if(game[p].has_input) {
                assert(game[p].remote_next<=game[p].offered_next);
                assert(game[p].captured<game[p].remote_next || game[p].captured-game[p].remote_next<SL_WINDOW);
            }
        }
        if(round==29) {
            uint8_t raw[SL_UDP_MAX];sl_input_packet parsed;size_t n=sl_game_inputs(&game[0],raw);
            assert(sl_decode_inputs(sid,0,raw,n,&parsed)==SL_OK);
            assert(game[1].lockstep.next==0 && game[0].captured==7 && parsed.first==0);
            printf("Asymmetric outage: A advanced to %u but retained frames %u..%u; B still at zero\n",
                game[0].lockstep.next,parsed.first,parsed.first+parsed.count-1);
        }
        for(unsigned p=0;p<2;p++){
            uint8_t raw[SL_UDP_MAX];size_t n=sl_game_inputs(&game[p],raw);assert(n);
            bool drop=(!p&&(round<30||(round>=80&&round<110)))||(p&&round>=160&&round<190);
            if(drop){outage++;continue;}
            sl_result r=sl_lan_receive(&lan[1-p],raw,n,now);
            assert(r==SL_OK||r==SL_STALE||r==SL_WAIT);
        }
        for(unsigned p=0;p<2;p++){
            uint8_t raw[SL_UDP_MAX];size_t n;
            sl_result r=sl_lan_next(&lan[p],now,100,raw,&n);
            if(r==SL_OK){assert(offer(&game[p],&sender[p],raw,n,now)==SL_OK);sl_lan_sent(&lan[p],now);}
            else assert(r==SL_WAIT);
            if(game[p].lockstep.next>=TICKS)continue;
            uint32_t f=game[p].lockstep.next;sl_input pair[2];
            r=sl_game_tick_delayed(&game[p],2,pair);
            if(r==SL_WAIT){stalls++;continue;}
            assert(r==SL_OK);
            for(unsigned j=0;j<2;j++){
                sl_input expected=sample(j,f);
                assert(pair[j].buttons==expected.buttons&&pair[j].x==expected.x&&pair[j].y==expected.y);
                digest[p]=digest[p]*131+pair[j].buttons+(uint8_t)pair[j].x+(uint8_t)pair[j].y;
            }
        }
        if(game[0].lockstep.next==TICKS&&game[1].lockstep.next==TICKS)break;
    }
    assert(game[0].lockstep.next==TICKS&&game[1].lockstep.next==TICKS&&digest[0]==digest[1]);
    printf("Recovered both peers to %u ticks; asymmetric omitted windows: %u; blocked ticks: %u; capture backpressure: %u; digest: %016llx\n",
        TICKS,outage,stalls,backpressure,(unsigned long long)digest[0]);
}
static void bounds(void) {
    sl_game game;sl_app_sender sender;uint8_t raw[SL_UDP_MAX];
    assert(sl_game_init(&game,sid,0)==SL_OK);sl_app_sender_init(&sender,sid);
    assert(sl_game_capture_next(&game,sample(0,0))==SL_OK);
    assert(sl_game_inputs(&game,raw)>0&&game.offered_next==1);
    assert(sl_game_capture_next(&game,sample(0,1))==SL_OK);
    assert(sl_game_capture_next(&game,sample(0,2))==SL_OK);
    assert(sl_game_capture(&game,sample(0,0))==SL_WAIT&&game.captured==2);
    sl_input remote[3]={sample(1,0),sample(1,1),sample(1,2)};
    size_t n=sl_encode_progress(raw,sid,1,0,1,remote,3);assert(n);
    assert(offer(&game,&sender,raw,n,0)==SL_OK&&game.remote_next==1);
    n=sl_encode_progress(raw,sid,1,0,0,remote,3);
    assert(offer(&game,&sender,raw,n,1)==SL_OK&&game.remote_next==1); /* reordered old progress */
    /* Captured local frames 1 and 2 have not yet been offered to the transport. */
    n=sl_encode_progress(raw,sid,1,0,2,remote,3);
    assert(offer(&game,&sender,raw,n,2)==SL_BAD&&game.failed&&game.remote_next==1);
    assert(!sl_encode_progress(raw,sid,1,0,4,remote,3));
    n=sl_encode_progress(raw,sid,1,0,0,remote,3);assert(n);
    memcpy(raw,"SL01",4);sl_input_packet decoded;
    assert(sl_decode_inputs(sid,1,raw,n,&decoded)==SL_BAD);
    puts("Reordered cumulative ACK cannot regress; unoffered frame ACK and legacy input version rejected");
}
int main(void){bounds();asymmetry();puts("PASS");return 0;}
