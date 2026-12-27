#include "lan.h"
#include <assert.h>
#include <stdio.h>
static const uint64_t sid=1234;
static sl_input sample(uint32_t f) { return (sl_input){(uint16_t)(f*5), (int8_t)(f%71), (int8_t)(-(int)(f%51))}; }
static size_t wire(uint8_t out[SL_UDP_MAX],uint64_t session,unsigned player,uint32_t first,unsigned count) {
    sl_input v[SL_WINDOW]; for(unsigned i=0;i<count;i++) v[i]=sample(first+i);
    return sl_encode(out,session,player,first,v,count);
}
static void progress(void) {
    sl_lan s;assert(sl_lan_init(&s,sid,0,0)==SL_OK);
    uint8_t p[SL_UDP_MAX],out[SL_UDP_MAX];size_t n,m;
    sl_input in[2]={sample(0),sample(1)};
    n=sl_encode_progress(p,sid,1,0,0,in,2);assert(sl_lan_receive(&s,p,n,10)==SL_OK);
    assert(s.last_progress==0); /* Capture is not consumption. */
    assert(sl_lan_next(&s,10,100,out,&m)==SL_OK);sl_lan_sent(&s,10);
    n=sl_encode_progress(p,sid,1,0,1,in,2);assert(sl_lan_receive(&s,p,n,20)==SL_OK);
    assert(s.peer_progress==1 && s.last_progress==20);
    assert(sl_lan_next(&s,20,100,out,&m)==SL_OK);sl_input_packet packet;
    assert(sl_decode_inputs(sid,1,out,m,&packet)==SL_OK&&packet.progress==1);
    sl_lan_sent(&s,20);
    n=sl_encode_progress(p,sid,1,0,0,in,2);assert(sl_lan_receive(&s,p,n,30)==SL_STALE);
    assert(s.peer_progress==1&&s.last_progress==20);
    assert(sl_lan_next(&s,30,100,out,&m)==SL_WAIT);
    assert(!sl_encode_progress(p,sid,1,0,3,in,2));
}
static void coalesce(void) {
    sl_lan s; assert(sl_lan_init(&s,sid,0,0)==SL_OK);
    uint8_t p[SL_UDP_MAX],q[SL_UDP_MAX]; size_t n,m; sl_input_packet decoded;
    n=wire(p,sid,1,4,4);
    assert(sl_lan_receive(&s,p,n,1)==SL_OK);
    assert(sl_lan_next(&s,1,100,q,&m)==SL_OK);
    assert(sl_decode_inputs(sid,1,q,m,&decoded)==SL_OK && decoded.first==4 && decoded.count==4);
    sl_lan_sent(&s,1);
    n=wire(p,sid,1,0,4);
    assert(sl_lan_receive(&s,p,n,2)==SL_OK);
    assert(sl_lan_next(&s,2,100,q,&m)==SL_OK);
    assert(sl_decode_inputs(sid,1,q,m,&decoded)==SL_OK && decoded.first==0 && decoded.count==8);
    sl_lan_sent(&s,2);
    assert(sl_lan_receive(&s,p,n,3)==SL_STALE);
    assert(sl_lan_next(&s,101,100,q,&m)==SL_WAIT);
    assert(sl_lan_next(&s,102,100,q,&m)==SL_OK); sl_lan_sent(&s,102);
    n=wire(p,sid+1,1,8,1);assert(sl_lan_receive(&s,p,n,103)==SL_STALE);
    n=wire(p,sid,0,8,1);assert(sl_lan_receive(&s,p,n,104)==SL_BAD && !s.failed);
    n=wire(p,sid,1,32,1);assert(sl_lan_receive(&s,p,n,105)==SL_WAIT && s.highest==7);
    n=wire(p,sid,1,8,1);assert(sl_lan_receive(&s,p,n-1,106)==SL_BAD && !s.failed);
    assert(sl_lan_receive(&s,p,n,107)==SL_OK);
    assert(sl_lan_next(&s,107,100,q,&m)==SL_OK);
    assert(sl_decode_inputs(sid,1,q,m,&decoded)==SL_OK && decoded.first==1 && decoded.count==8);
    sl_lan_sent(&s,107);
    n=wire(p,sid,1,0,1); assert(sl_lan_receive(&s,p,n,108)==SL_STALE);
    n=wire(p,sid,1,8,1);p[n-1]^=1;
    assert(sl_lan_receive(&s,p,n,109)==SL_CONFLICT && s.failed);
    assert(sl_lan_next(&s,109,100,q,&m)==SL_BAD);
    assert(sl_lan_init(&s,sid+2,0,0)==SL_OK);
    n=wire(p,sid+2,1,8,1);assert(sl_lan_receive(&s,p,n,1)==SL_WAIT && !s.have_input);
    n=sl_encode_progress(p,sid+2,1,0,1,(sl_input[]){sample(0)},1);assert(sl_lan_receive(&s,p,n,10)==SL_OK);
    assert(sl_lan_receive(&s,p,n,100)==SL_STALE);
    assert(!sl_lan_expired(&s,109,100));assert(sl_lan_expired(&s,110,100));
}
int main(void) {
    progress();coalesce();
    sl_lan s;assert(sl_lan_init(&s,sid,0,0)==SL_OK);
    unsigned forwarded=0; uint8_t p[SL_UDP_MAX],q[SL_UDP_MAX]; size_t n,m;
    for(uint32_t f=0;f<4096;f++) {
        uint32_t count=f<SL_WINDOW-1?f+1:SL_WINDOW;
        n=wire(p,sid,1,f-count+1,count);
        assert(sl_lan_receive(&s,p,n,f)==SL_OK);
        assert(sl_lan_receive(&s,p,n,f)==SL_STALE);
        assert(sl_lan_next(&s,f,100,q,&m)==SL_OK);
        sl_input_packet d;assert(sl_decode_inputs(sid,1,q,m,&d)==SL_OK);
        assert(d.first==f-count+1 && d.count==count);
        for(unsigned i=0;i<d.count;i++) {
            sl_input v=sample(d.first+i);
            assert(v.buttons==d.input[i].buttons && v.x==d.input[i].x && v.y==d.input[i].y);
        }
        sl_lan_sent(&s,f);forwarded++;
        assert(sl_lan_next(&s,f,100,q,&m)==SL_WAIT);
    }
    printf("LAN input windows coalesced: %u; duplicate windows suppressed: 4096; cache slots: %u\n",forwarded,SL_WINDOW);
    puts("Reordering, gap fill, wrong session/player, truncation, conflicting input and idle timeout verified\nPASS");return 0;
}
