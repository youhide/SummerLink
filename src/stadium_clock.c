#include "stadium_clock.h"
#include <string.h>
#include <stddef.h>
_Static_assert(offsetof(sl_stadium_clock,state)==0 && offsetof(sl_stadium_clock,draws)==12 &&
    offsetof(sl_stadium_clock,active)==28 && offsetof(sl_stadium_clock,failed)==29,
    "MIPS counter-hook state ABI");

/* SplitMix64 finalizer for domain-separated initial states; xorshift32 for
   repeatable non-cryptographic counter replacements. No hardware timing. */
static uint64_t mix(uint64_t v) {
    v=(v^(v>>30))*UINT64_C(0xbf58476d1ce4e5b9);
    v=(v^(v>>27))*UINT64_C(0x94d049bb133111eb);
    return v^(v>>31);
}
sl_result sl_stadium_clock_init(sl_stadium_clock *c,uint64_t session,uint32_t match) {
    if(!session || !match)return SL_BAD;
    memset(c,0,sizeof *c);
    for(unsigned i=0;i<SL_STADIUM_CLOCK_DOMAINS;i++) {
        uint64_t v=mix(session^mix(((uint64_t)match<<32)|(i+1)));
        c->state[i]=(uint32_t)v;
        if(!c->state[i])c->state[i]=i+1;
    }
    return SL_OK;
}
sl_result sl_stadium_clock_begin(sl_stadium_clock *c,uint32_t tick) {
    if(c->failed || c->active || tick!=c->next_tick || tick==UINT32_MAX) {
        c->failed=true;return SL_BAD;
    }
    c->active=true;return SL_OK;
}
sl_result sl_stadium_clock_read(sl_stadium_clock *c,sl_stadium_domain domain,uint32_t *out) {
    unsigned d=(unsigned)domain;
    if(c->failed || !c->active || d>=SL_STADIUM_CLOCK_DOMAINS || !out ||
       c->draws[d]==UINT32_MAX) {c->failed=true;return SL_BAD;}
    uint32_t x=c->state[d];
    x^=x<<13;x^=x>>17;x^=x<<5;
    c->state[d]=x;c->draws[d]++;*out=x;
    return SL_OK;
}
sl_result sl_stadium_clock_end(sl_stadium_clock *c) {
    if(c->failed || !c->active) {c->failed=true;return SL_BAD;}
    c->active=false;c->next_tick++;return SL_OK;
}
