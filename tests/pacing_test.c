#include "pacing.h"
#include "lan.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
enum { TICKS=2048, FLIGHTS=128 };
static const uint64_t sid=0x1234abcdu;
typedef struct {bool valid;unsigned target;uint64_t due;size_t n;uint8_t p[SL_UDP_MAX];} flight;
static flight queue[FLIGHTS];
static unsigned loss,delivered,late,waits,capped,peak;
static sl_input sample(unsigned p,uint32_t f) {return (sl_input){(uint16_t)(f*17+p*103),(int8_t)(f%75),(int8_t)(-(int)(f%85))};}
static void send_window(const sl_game *g,unsigned peer,uint64_t time,unsigned seq) {
    uint8_t p[SL_UDP_MAX];size_t n=sl_game_inputs(g,p);if(!n)return;
    if(seq%5==0 || (seq%83>=40 && seq%83<=49)) {loss++;return;}
    unsigned used=0,free_slot=FLIGHTS;
    for(unsigned i=0;i<FLIGHTS;i++) {
        if(queue[i].valid) used++;else if(free_slot==FLIGHTS)free_slot=i;
    }
    assert(free_slot<FLIGHTS);
    if(used+1>peak)peak=used+1;
    static const unsigned delay[]={0,17000,43000,6000,81000,3000,28000};
    queue[free_slot]=(flight){.valid=true,.target=peer,.due=time+delay[seq%7],.n=n};
    memcpy(queue[free_slot].p,p,n);
}
static void controls(sl_game *game,sl_app_sender *sender,sl_lan *router,uint64_t now) {
    uint8_t p[SL_UDP_MAX];size_t n;
    sl_result r=sl_lan_next(router,now/1000,100,p,&n);
    if(r==SL_WAIT)return;
    assert(r==SL_OK && sl_app_begin(sender,p,n)==SL_OK);
    const uint8_t *wire;size_t len;uint8_t ack[SL_APP_HEADER];
    assert(sl_app_send_due(sender,now/1000,100,&wire,&len)==SL_OK);
    assert(sl_game_remote(game,wire,len,ack)==SL_OK);
    assert(sl_app_ack(sender,ack,sizeof ack)==SL_OK);sl_lan_sent(router,now/1000);
}
static void simulation(void) {
    sl_game g[2];sl_pacer p[2];sl_lan router[2];sl_app_sender sender[2];
    const uint64_t start[]={0,25000};
    uint64_t next_send[2]={0,25000},digest[2]={0},last_tick[2]={0};
    unsigned sequences[2]={0};
    for(unsigned j=0;j<2;j++) {
        assert(sl_game_init(&g[j],sid,j)==SL_OK);
        assert(sl_pacer_init(&p[j],j?16680:16667,2,start[j])==SL_OK);
        assert(sl_lan_init(&router[j],sid,j,0)==SL_OK);sl_app_sender_init(&sender[j],sid);
    }
    uint64_t now=0;
    for(;now<120000000;now+=1000) {
        for(unsigned j=0;j<2;j++) if(now>=start[j]) {
            if(sl_pacer_sample_due(&p[j],now)) {
                uint32_t f=g[j].has_input?g[j].captured+1:0;
                sl_result r=sl_game_capture_next(&g[j],sample(j,f));
                if(r==SL_WAIT)capped++;else assert(r==SL_OK);
            }
            if(now>=next_send[j]) {next_send[j]=now+8000;send_window(&g[j],1-j,now,sequences[j]++);}
        }
        /* Deliver in arbitrary slot order; varying delay supersedes send order. */
        for(unsigned i=0;i<FLIGHTS;i++) if(queue[i].valid && queue[i].due<=now) {
            flight *q=&queue[i];sl_result r=sl_lan_receive(&router[q->target],q->p,q->n,now/1000);
            assert(r==SL_OK || r==SL_STALE || r==SL_WAIT);if(r==SL_STALE)late++;
            q->valid=false;delivered++;
        }
        for(unsigned j=0;j<2;j++) if(now>=start[j]) {
            controls(&g[j],&sender[j],&router[j],now);
            if(g[j].lockstep.next<TICKS) {
                sl_input pair[2];uint32_t f=g[j].lockstep.next;
                sl_result r=sl_pacer_tick(&p[j],&g[j],now,pair);
                if(r==SL_OK) {
                    if(f)assert(now-last_tick[j]>=p[j].period_us);
                    last_tick[j]=now;
                    for(unsigned k=0;k<2;k++) {
                        sl_input expected=sample(k,f);
                        assert(pair[k].buttons==expected.buttons && pair[k].x==expected.x && pair[k].y==expected.y);
                        digest[j]=digest[j]*131+pair[k].buttons+(uint8_t)pair[k].x+(uint8_t)pair[k].y;
                    }
                } else {assert(r==SL_WAIT);waits++;}
            }
            if(g[j].has_input) assert(g[j].captured<g[j].lockstep.next || g[j].captured-g[j].lockstep.next<SL_WINDOW);
        }
        if(g[0].lockstep.next==TICKS && g[1].lockstep.next==TICKS)break;
    }
    assert(g[0].lockstep.next==TICKS && g[1].lockstep.next==TICKS && digest[0]==digest[1]);
    printf("Paced ticks per peer: %u; simulated elapsed: %.3f s; lost windows: %u; delivered: %u; stale/duplicate: %u\n",TICKS,now/1000000.0,loss,delivered,late);
    printf("Bounded capture waits: %u; tick waits: %u; peak delayed datagrams: %u; equal digest: %016llx\n",capped,waits,peak,(unsigned long long)digest[0]);
}
static void edges(void) {
    sl_game g;sl_pacer p;sl_input out[2];
    assert(sl_game_init(&g,sid,0)==SL_OK && sl_pacer_init(&p,1000,2,0)==SL_OK);
    assert(sl_pacer_sample_due(&p,0));assert(!sl_pacer_sample_due(&p,0));
    assert(sl_game_capture_next(&g,sample(0,0))==SL_OK);
    assert(sl_put(&g.lockstep,1,0,sample(1,0))==SL_OK);
    assert(sl_pacer_tick(&p,&g,0,out)==SL_WAIT); /* lookahead */
    assert(sl_pacer_sample_due(&p,10000));assert(!sl_pacer_sample_due(&p,10000)); /* no burst */
    assert(sl_game_capture_next(&g,sample(0,1))==SL_OK);
    assert(sl_pacer_sample_due(&p,11000));
    assert(sl_game_capture_next(&g,sample(0,2))==SL_OK);
    assert(sl_pacer_tick(&p,&g,11000,out)==SL_OK);
    assert(sl_pacer_tick(&p,&g,11000,out)==SL_WAIT);
    assert(!sl_pacer_sample_due(&p,10999) && p.failed);
}
int main(void){edges();simulation();puts("PASS");return 0;}
