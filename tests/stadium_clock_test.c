#include "stadium_clock.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
    sl_stadium_clock a,b,c;
    uint32_t x,y;
    assert(sl_stadium_clock_init(&a,123,1)==SL_OK);
    assert(sl_stadium_clock_init(&b,123,1)==SL_OK);
    assert(sl_stadium_clock_init(&c,123,2)==SL_OK);
    assert(sl_stadium_clock_begin(&c,0)==SL_OK);
    assert(sl_stadium_clock_read(&c,SL_STADIUM_BATTLE_RANDOM,&x)==SL_OK);
    assert(sl_stadium_clock_begin(&a,0)==SL_OK);
    assert(sl_stadium_clock_read(&a,SL_STADIUM_BATTLE_RANDOM,&y)==SL_OK && x!=y);
    assert(sl_stadium_clock_begin(&b,0)==SL_OK);
    assert(sl_stadium_clock_read(&b,SL_STADIUM_BATTLE_RANDOM,&x)==SL_OK && x==y);
    assert(sl_stadium_clock_end(&a)==SL_OK && sl_stadium_clock_end(&b)==SL_OK);
    for(uint32_t t=1;t<=4096;t++) {
        assert(sl_stadium_clock_begin(&a,t)==SL_OK);
        assert(sl_stadium_clock_begin(&b,t)==SL_OK);
        for(unsigned d=0;d<SL_STADIUM_CLOCK_DOMAINS;d++) {
            assert(sl_stadium_clock_read(&a,(sl_stadium_domain)d,&x)==SL_OK);
            assert(sl_stadium_clock_read(&b,(sl_stadium_domain)d,&y)==SL_OK && x==y);
        }
        assert(sl_stadium_clock_end(&a)==SL_OK && sl_stadium_clock_end(&b)==SL_OK);
    }
    /* The independent domains avoid timing contamination across RNG purposes.
       Different calls within one domain must still be detected by state checks. */
    assert(sl_stadium_clock_init(&a,123,1)==SL_OK && sl_stadium_clock_init(&b,123,1)==SL_OK);
    assert(sl_stadium_clock_begin(&a,0)==SL_OK && sl_stadium_clock_begin(&b,0)==SL_OK);
    assert(sl_stadium_clock_read(&a,SL_STADIUM_AI_SEED,&x)==SL_OK);
    assert(sl_stadium_clock_read(&a,SL_STADIUM_BATTLE_RANDOM,&x)==SL_OK);
    assert(sl_stadium_clock_read(&b,SL_STADIUM_BATTLE_RANDOM,&y)==SL_OK && x==y);
    assert(sl_stadium_clock_end(&a)==SL_OK);
    assert(sl_stadium_clock_read(&a,SL_STADIUM_ACCURACY,&x)==SL_BAD);
    assert(sl_stadium_clock_begin(&a,1)==SL_BAD);
    assert(sl_stadium_clock_init(&a,123,1)==SL_OK);
    assert(sl_stadium_clock_begin(&a,1)==SL_BAD);
    assert(sl_stadium_clock_init(&a,123,1)==SL_OK);
    a.next_tick=UINT32_MAX;
    assert(sl_stadium_clock_begin(&a,UINT32_MAX)==SL_BAD);
    assert(sl_stadium_clock_init(&a,123,1)==SL_OK);
    assert(sl_stadium_clock_begin(&a,0)==SL_OK);
    a.draws[0]=UINT32_MAX;
    assert(sl_stadium_clock_read(&a,SL_STADIUM_BATTLE_RANDOM,&x)==SL_BAD);
    puts("Stadium clock: 12288 paired draws, independent domains and fail-closed boundaries passed");
}
