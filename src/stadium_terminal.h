#ifndef SUMMERLINK_STADIUM_TERMINAL_H
#define SUMMERLINK_STADIUM_TERMINAL_H
#include "summerlink.h"
#include <string.h>
/* Native game-to-bridge semantic terminal messages. Distinct from input
 * windows and from authenticated host-to-host terminal datagrams. */
#define SL_TERMINAL_MAGIC "SLT0"
enum { SL_TERMINAL_SIZE=28,SL_TERMINAL_OUTCOME=1,SL_TERMINAL_END=2,SL_TERMINAL_CONFIRM=3 };
typedef struct {uint64_t session,digest;uint32_t frame;uint8_t type,role,winner;} sl_terminal;
static inline uint64_t sl_terminal_get(const uint8_t *p,unsigned n){
    uint64_t v=0;for(unsigned i=0;i<n;i++)v=v<<8|p[i];return v;
}
static inline void sl_terminal_put(uint8_t *p,uint64_t v,unsigned n){
    for(unsigned i=n;i>0;i--){p[i-1]=(uint8_t)v;v>>=8;}
}
static inline bool sl_terminal_valid(const sl_terminal *m){
    return m->session&&m->digest&&m->frame&&m->role<2&&m->winner>=1&&m->winner<=2&&
           (m->type==SL_TERMINAL_OUTCOME||m->type==SL_TERMINAL_END||m->type==SL_TERMINAL_CONFIRM);
}
static inline size_t sl_terminal_encode(uint8_t p[SL_TERMINAL_SIZE],const sl_terminal *m){
    if(!sl_terminal_valid(m))return 0;
    memcpy(p,SL_TERMINAL_MAGIC,4);p[4]=m->type;p[5]=m->role;p[6]=m->winner;p[7]=0;
    sl_terminal_put(p+8,m->session,8);sl_terminal_put(p+16,m->frame,4);sl_terminal_put(p+20,m->digest,8);
    return SL_TERMINAL_SIZE;
}
static inline bool sl_terminal_decode(const uint8_t *p,size_t n,sl_terminal *m){
    if(n!=SL_TERMINAL_SIZE||memcmp(p,SL_TERMINAL_MAGIC,4)||p[7])return false;
    sl_terminal v={sl_terminal_get(p+8,8),sl_terminal_get(p+20,8),(uint32_t)sl_terminal_get(p+16,4),p[4],p[5],p[6]};
    if(!sl_terminal_valid(&v))return false;
    *m=v;return true;
}
#endif
