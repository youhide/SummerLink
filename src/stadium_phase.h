#ifndef SUMMERLINK_STADIUM_PHASE_H
#define SUMMERLINK_STADIUM_PHASE_H
#include "stadium_action.h"
/* One-way explicit boundary: no further raw SI inputs after this frontier. */
#define SL_PHASE_MAGIC "SLB0"
enum { SL_PHASE_SIZE=28 };
typedef struct { uint64_t session; uint32_t frontier; uint8_t role; } sl_phase;
static inline size_t sl_phase_encode(uint8_t p[SL_PHASE_SIZE],const sl_phase *v){
    if(!v->session||!v->frontier||v->role>1)return 0;
    memset(p,0,SL_PHASE_SIZE);memcpy(p,SL_PHASE_MAGIC,4);p[4]=v->role;
    sl_action_put(p+8,v->session,8);sl_action_put(p+16,v->frontier,4);return SL_PHASE_SIZE;
}
static inline bool sl_phase_decode(const uint8_t *p,size_t n,sl_phase *v){
    if(n!=SL_PHASE_SIZE||memcmp(p,SL_PHASE_MAGIC,4))return false;
    sl_phase a={sl_action_get(p+8,8),(uint32_t)sl_action_get(p+16,4),p[4]};
    uint8_t check[SL_PHASE_SIZE];
    if(!sl_phase_encode(check,&a)||memcmp(check,p,n))return false;
    *v=a;return true;
}
#endif
