#ifndef SUMMERLINK_STADIUM_ACTION_H
#define SUMMERLINK_STADIUM_ACTION_H
#include "summerlink.h"
#include <string.h>
/* Semantic battle action, independent of controller/VI frame counts. A
 * two-role decision always records both roles, including an explicit PASS
 * for the non-replacing participant in a one-sided forced replacement. */
#define SL_ACTION_MAGIC "SAC1"
enum { SL_ACTION_SIZE=28,SL_ACTION_MOVE=1,SL_ACTION_SWITCH=2,SL_ACTION_PASS=3,SL_ACTION_FORCED=4 };
typedef struct {
    uint64_t session,digest;
    uint32_t decision;
    uint8_t role,mask,kind,slot;
} sl_action;
static inline uint64_t sl_action_get(const uint8_t *p,unsigned n){
    uint64_t x=0;for(unsigned i=0;i<n;i++)x=x<<8|p[i];return x;
}
static inline void sl_action_put(uint8_t *p,uint64_t x,unsigned n){
    for(unsigned i=n;i>0;i--){p[i-1]=(uint8_t)x;x>>=8;}
}
static inline bool sl_action_valid(const sl_action *a){
    if(!a->session||!a->digest||!a->decision||a->decision==UINT32_MAX||a->role>1||!a->mask||a->mask>3)return false;
    if(!(a->mask&(1u<<a->role)))return a->kind==SL_ACTION_PASS&&a->slot==0;
    if(a->kind==SL_ACTION_MOVE)return a->slot<4;
    if(a->kind==SL_ACTION_SWITCH)return a->slot<6;
    if(a->kind==SL_ACTION_FORCED)return a->slot<=4;
    return false;
}
static inline size_t sl_action_encode(uint8_t p[SL_ACTION_SIZE],const sl_action *a){
    if(!sl_action_valid(a))return 0;
    memcpy(p,SL_ACTION_MAGIC,4);p[4]=a->role;p[5]=a->mask;p[6]=a->kind;p[7]=a->slot;
    sl_action_put(p+8,a->session,8);sl_action_put(p+16,a->decision,4);sl_action_put(p+20,a->digest,8);
    return SL_ACTION_SIZE;
}
static inline bool sl_action_decode(const uint8_t *p,size_t n,sl_action *a){
    if(n!=SL_ACTION_SIZE||memcmp(p,SL_ACTION_MAGIC,4))return false;
    sl_action v={sl_action_get(p+8,8),sl_action_get(p+20,8),(uint32_t)sl_action_get(p+16,4),p[4],p[5],p[6],p[7]};
    if(!sl_action_valid(&v))return false;
    *a=v;return true;
}
static inline bool sl_action_same(const sl_action *a,const sl_action *b){
    return a->session==b->session&&a->digest==b->digest&&a->decision==b->decision&&
           a->role==b->role&&a->mask==b->mask&&a->kind==b->kind&&a->slot==b->slot;
}
typedef struct {
    uint64_t session,digest;
    uint32_t next;
    uint8_t mask,seen;
    bool active,failed;
    sl_action pair[2];
} sl_action_gate;
sl_result sl_action_gate_init(sl_action_gate *,uint64_t session);
sl_result sl_action_gate_begin(sl_action_gate *,uint64_t digest,unsigned mask);
sl_result sl_action_gate_submit(sl_action_gate *,const sl_action *);
sl_result sl_action_gate_take(sl_action_gate *,sl_action out[2]);
#endif
