/* Original freestanding cartridge runtime. Disabled by default. Hardware
 * access is a candidate implementation until the PI/SC64 boundary is tested. */
#include "stadium_runtime.h"
#include "stadium_clock.h"
#include <stdint.h>

#define CONFIG_MAGIC UINT32_C(0x534c4346)
#define STATUS_MARKER UINT32_C(0x534c5254)
#define PI_HANDLE (*(void *volatile *)UINT32_C(0x800ff9a8))
#define GET_COUNT ((uint32_t (*)(void))UINT32_C(0x8005be40))
#define PI_READ ((int (*)(void *,uint32_t,uint32_t *))UINT32_C(0x80063240))
#define PI_WRITE ((int (*)(void *,uint32_t,uint32_t))UINT32_C(0x80063850))
/* The private generator can opt in with a role/session configuration.
 * Never embed an authentication key here; the network bridge owns it. */
typedef struct {uint32_t magic,role,session_hi,session_lo;} sl_config;
const volatile sl_config sl_retail_config __attribute__((section(".sl_config"),used))={0,0,0,0};
static sl_stadium_runtime runtime;
static bool enabled,clock_failed,outcome_queued,battle_mode;
static sl_action_gate action_gate;
static uint32_t last_count,fraction;
static uint64_t elapsed_us;
volatile uint32_t sl_retail_status __attribute__((section(".sl_status"),used));
typedef struct {uint32_t ready,winner,digest_hi,digest_lo,ended;} outcome_record;
volatile outcome_record sl_retail_outcome __attribute__((section(".sl_outcome"),used));
static uint64_t time_us(void){
    uint32_t now=GET_COUNT(),delta=now-last_count;
    last_count=now;
    if(delta>UINT32_C(0x80000000)){clock_failed=true;return elapsed_us;}
    /* Count runs at 46.875 MHz: exactly 375 ticks per eight microseconds. */
    uint32_t part=(delta%375u)*8u+fraction;
    elapsed_us+=(uint64_t)(delta/375u)*8u+part/375u;
    fraction=part%375u;
    return elapsed_us;
}
#ifdef SL_RETAIL_MOCK_IO
/* Explicit emulator-only virtual SC64 word bus. No hardware operations. The
 * debugger/host services these six words exactly as a device, not game pads. */
#define MOCK ((volatile uint32_t*)UINT32_C(0x803fe000))
__attribute__((section(".sl_mock_signal"),noinline,used))
static void sl_mock_signal(void){__asm__ volatile("" ::: "memory");}
static bool mock_transfer(uint32_t op,uint32_t address,uint32_t *value){
    uint32_t token=MOCK[0]+1;
    if(!token||MOCK[4]!=MOCK[0])return false;
    MOCK[1]=op;MOCK[2]=address;MOCK[3]=*value;MOCK[5]=0;MOCK[0]=token;
    sl_mock_signal();
    for(unsigned i=0;i<10000;i++)if(MOCK[4]==token){
        *value=MOCK[3];return MOCK[5]==1;
    }
    return false;
}
bool sl_retail_pi_read(void *unused,uint32_t address,uint32_t *value){
    (void)unused;*value=0;return mock_transfer(1,address,value);
}
bool sl_retail_pi_write(void *unused,uint32_t address,uint32_t value){
    (void)unused;return mock_transfer(2,address,&value);
}
#else
bool sl_retail_pi_read(void *unused,uint32_t address,uint32_t *value){
    (void)unused;
    void *h=PI_HANDLE;
    return h&&PI_READ(h,address&UINT32_C(0x0fffffff),value)==0;
}
bool sl_retail_pi_write(void *unused,uint32_t address,uint32_t value){
    (void)unused;
    void *h=PI_HANDLE;
    return h&&PI_WRITE(h,address&UINT32_C(0x0fffffff),value)==0;
}
#endif
void sl_retail_boot(void){
    sl_stadium_runtime_init(&runtime);
    enabled=false;clock_failed=false;outcome_queued=false;battle_mode=false;elapsed_us=0;fraction=0;
    last_count=GET_COUNT();
    sl_retail_status=STATUS_MARKER;
    if(sl_retail_config.magic!=CONFIG_MAGIC){
        if(sl_retail_config.magic!=0)sl_retail_status=1;
        *(volatile uint32_t*)UINT32_C(0x800005b4)=STATUS_MARKER;
        return;
    }
    uint64_t session=(uint64_t)sl_retail_config.session_hi<<32|sl_retail_config.session_lo;
    if(!session||sl_retail_config.role>1){
        sl_retail_status=1;*(volatile uint32_t*)UINT32_C(0x800005b4)=STATUS_MARKER;return;
    }
    sl_stadium_clock seed;
    if(sl_stadium_clock_init(&seed,session,1)!=SL_OK){sl_retail_status=1;*(volatile uint32_t*)UINT32_C(0x800005b4)=STATUS_MARKER;return;}
    volatile uint32_t *const states[]={ (volatile uint32_t*)UINT32_C(0x80050cd4),
        (volatile uint32_t*)UINT32_C(0x80050dd4),(volatile uint32_t*)UINT32_C(0x800510f4)};
    for(unsigned i=0;i<3;i++){states[i][0]=seed.state[i];states[i][1]=0;}
    /* Separate cosmetic RNG domain: different animation call counts cannot
       change any authoritative battle/accuracy/AI random sequence. */
    if(sl_stadium_clock_init(&seed,session,2)!=SL_OK){sl_retail_status=1;return;}
    volatile uint32_t *animation=(volatile uint32_t*)UINT32_C(0x8005e424);
    animation[0]=seed.state[0];animation[1]=0;
    *(volatile uint32_t*)UINT32_C(0x800005b0)=1;
    if(sl_action_gate_init(&action_gate,session)!=SL_OK){sl_retail_status=1;return;}
    enabled=true;sl_retail_status=2;
    *(volatile uint32_t*)UINT32_C(0x800005b4)=STATUS_MARKER;
}
/* Stable numeric terminal observation: party species, HP, status, PP and
 * authoritative native RNG state. No rendered-frame/presentation data. */
static uint64_t canonical_outcome(unsigned winner){
    uint64_t digest=(UINT64_C(14695981039346656037)^winner)*UINT64_C(1099511628211);
    unsigned seen=0;
    for(unsigned role_index=0;role_index<2;role_index++){
        for(unsigned slot=0;slot<4;slot++){
            volatile uint8_t *team=(volatile uint8_t*)(UINT32_C(0x800ae674)+0x21c*slot);
            unsigned n=team[2];
            if(team[1]!=role_index||!team[0]||!n||n>6)continue;
            seen|=1u<<role_index;
            digest=(digest^n)*UINT64_C(1099511628211);
            for(unsigned i=0;i<n;i++){
                volatile uint8_t *mon=team+0x1c+0x54*i;
                const unsigned fields[]={0,2,3,5,0x20,0x21,0x22,0x23};
                for(unsigned j=0;j<sizeof fields/sizeof fields[0];j++)
                    digest=(digest^mon[fields[j]])*UINT64_C(1099511628211);
            }
            break;
        }
    }
    if(seen!=3)return 0;
    volatile uint32_t *const states[]={ (volatile uint32_t*)UINT32_C(0x80050cd4),
        (volatile uint32_t*)UINT32_C(0x80050dd4),(volatile uint32_t*)UINT32_C(0x800510f4)};
    for(unsigned i=0;i<3;i++){
        digest=(digest^states[i][0])*UINT64_C(1099511628211);
        digest=(digest^states[i][1])*UINT64_C(1099511628211);
    }
    return digest;
}
void sl_retail_capture_outcome(uint32_t overlay){
    if(!enabled||sl_retail_outcome.ready)return;
    if(!battle_mode){
        if(sl_stadium_runtime_enter_actions(&runtime)!=SL_OK){sl_retail_status=4;return;}
        sl_phase phase={runtime.game.lockstep.session,runtime.game.lockstep.next,(uint8_t)runtime.game.player};
        uint8_t wire[SL_PHASE_SIZE];
        if(!sl_phase_encode(wire,&phase)||sl_cart_queue_phase(&runtime.cart,wire,sizeof wire)!=SL_OK){sl_retail_status=4;return;}
        battle_mode=true;
    }
    if(overlay<UINT32_C(0x80100000)||overlay>UINT32_C(0x80360000))return;
    uint32_t scene=*(volatile uint32_t*)(overlay+0x902d0);
    if(scene<UINT32_C(0x80100000)||scene>UINT32_C(0x803eff00))return;
    unsigned winner=*(volatile uint32_t*)(scene+0x40);
    if(winner<1||winner>2)return;
    uint64_t digest=canonical_outcome(winner);
    if(!digest)return;
    sl_retail_outcome.winner=winner;
    sl_retail_outcome.digest_hi=(uint32_t)(digest>>32);
    sl_retail_outcome.digest_lo=(uint32_t)digest;
    sl_retail_outcome.ready=1;
}
/* Exact Rev 2 semantic decision boundary, invoked before either original
 * action-commit function. The original game has already marked both UI
 * selections ready; only the role-owned legal action is authoritative. */
static volatile uint8_t *participant(uint32_t overlay,unsigned role){
    for(unsigned i=0;i<2;i++){
        uint32_t p=*(volatile uint32_t*)(overlay+0x900a0+4*i);
        if(p<UINT32_C(0x80100000)||p>UINT32_C(0x803ef000)||(p&3))continue;
        uint32_t team=*(volatile uint32_t*)(p+0x724);
        if(team<UINT32_C(0x80000000)||team>UINT32_C(0x803ef000))continue;
        if(*(volatile uint8_t*)(team+1)==role)return (volatile uint8_t*)p;
    }
    return 0;
}
static uint32_t word(volatile uint8_t *p,unsigned offset){
    return *(volatile uint32_t*)(p+offset);
}
static void set_word(volatile uint8_t *p,unsigned offset,uint32_t value){
    *(volatile uint32_t*)(p+offset)=value;
}
static uint64_t decision_digest(volatile uint8_t *players[2]){
    uint64_t d=canonical_outcome(0);
    if(!d)return 0;
    for(unsigned p=0;p<2;p++){
        volatile uint8_t *state=players[p]+0x654,*r=state+0x38;
        d=(d^word(state,8))*UINT64_C(1099511628211);
        d=(d^state[0x2d])*UINT64_C(1099511628211);
        /* Authoritative conditions, effect durations, move restrictions and
           stat stages; deliberately exclude UI cursor/camera/animation. */
        const unsigned fields[]={0x15,0x4c,0x4d,0x4e,0x4f,0x50,0x51,0x52,0x57,0x58,0x59,
                                0x5c,0x5d,0x5e,0x5f,0x60,0x61,0x62,0x63};
        for(unsigned i=0;i<sizeof fields/sizeof fields[0];i++)d=(d^r[fields[i]])*UINT64_C(1099511628211);
    }
    return d;
}
static bool move_legal(volatile uint8_t *state,unsigned slot){
    volatile uint8_t *r=state+0x38;
    return slot<4&&r[0x1f+slot]>0&&r[0x1f+slot]<=165&&(r[0x32+slot]&0x3f)&&
       (!(r[0x52]&15)||(r[0x52]>>4)!=slot);
}
static bool switch_legal(volatile uint8_t *p,unsigned slot){
    volatile uint8_t *s=p+0x654;
    uint32_t team=word(p,0x724);
    if(team<UINT32_C(0x80000000)||team>UINT32_C(0x803ef000))return false;
    volatile uint8_t *t=(volatile uint8_t*)team;
    return t[2]<=6&&slot<t[2]&&slot!=word(s,8)&&*(volatile uint16_t*)(t+0x1c+slot*0x54+2)!=0;
}
static bool capture_choice(volatile uint8_t *p,sl_action *a){
    volatile uint8_t *s=p+0x654;
    if(!(a->mask&(1u<<a->role))){a->kind=SL_ACTION_PASS;a->slot=0;return true;}
    if(word(s,0x10)!=3)return false;
    uint32_t command=word(s,4),slot;
    if(command==2){
        slot=word(s,0x18);
        if(!switch_legal(p,slot))return false;
        a->kind=SL_ACTION_SWITCH;a->slot=(uint8_t)slot;return true;
    }
    if(command!=1)return false;
    slot=word(s,0x14);
    if(s[0x2a]||slot==4){
        if(slot>4)return false;
        a->kind=SL_ACTION_FORCED;a->slot=(uint8_t)slot;return true;
    }
    if(!move_legal(s,slot))return false;
    a->kind=SL_ACTION_MOVE;a->slot=(uint8_t)slot;return true;
}
static bool apply_choice(volatile uint8_t *p,const sl_action *a){
    volatile uint8_t *s=p+0x654;
    if(word(s,0x10)!=3)return false;
    if(a->kind==SL_ACTION_PASS)return true;
    if(a->kind==SL_ACTION_FORCED){
        /* Forced/locked actions are computed by the original game. Never
           replace them with a disagreeing externally chosen action. */
        return word(s,4)==1&&word(s,0x14)==a->slot&&(s[0x2a]||a->slot==4);
    }
    if(a->kind==SL_ACTION_MOVE){
        if(s[0x2a]||s[0x2d]==0x10||!move_legal(s,a->slot))return false;
        set_word(s,4,1);set_word(s,0x14,a->slot);
    }else if(a->kind==SL_ACTION_SWITCH){
        if(!switch_legal(p,a->slot))return false;
        set_word(s,4,2);set_word(s,0x18,a->slot);
    }else return false;
    set_word(s,0x10,3);
    *(volatile uint16_t*)(s+0x1e)=0;
    s[0x1c]=0;
    return true;
}
void sl_retail_collect_proxy(volatile uint8_t *p,volatile uint8_t *other,uint32_t overlay){
    void (*original)(volatile uint8_t *,volatile uint8_t *)=(void(*)(volatile uint8_t *,volatile uint8_t *))(overlay+0xf794);
    original(p,other);
    if(!enabled||!battle_mode)return;
    uint32_t team=word(p,0x724);
    if(team<UINT32_C(0x80000000)||team>UINT32_C(0x803ef000))return;
    unsigned role=*(volatile uint8_t*)(team+1);
    volatile uint8_t *state=p+0x654;
    if(role==runtime.game.player||role>1||word(state,0x10)==3)return;
    /* The remote menu's local placeholder is never committed: the barrier
       substitutes the authenticated role-owned choice before original commit.
       Use the game's own legal automatic-choice routines, not guessed slots. */
    if(state[0x2d]==0x10){
        set_word(state,4,2);
        ((void(*)(volatile uint8_t*))(overlay+0xd638))(p);
    }else{
        ((void(*)(volatile uint8_t*))(overlay+0xd5bc))(p);
    }
}
int sl_retail_commit_barrier(uint32_t overlay){
    if(!enabled)return 0;
    if(!battle_mode||!runtime.started||*(volatile uint8_t*)UINT32_C(0x800af85d)!=0)return -1;
    volatile uint8_t *players[2]={participant(overlay,0),participant(overlay,1)};
    if(!players[0]||!players[1])return -1;
    unsigned forced=(players[0][0x654+0x2d]==0x10?1u:0u)|(players[1][0x654+0x2d]==0x10?2u:0u);
    unsigned mask=forced?forced:3;
    uint64_t d=decision_digest(players);
    if(sl_action_gate_begin(&action_gate,d,mask)!=SL_OK)return -1;
    unsigned role=runtime.game.player;
    sl_action local={runtime.game.lockstep.session,d,action_gate.next,(uint8_t)role,(uint8_t)mask,0,0};
    if(!capture_choice(players[role],&local)||sl_action_gate_submit(&action_gate,&local)!=SL_OK)return -1;
    uint8_t p[SL_ACTION_SIZE];
    if(!sl_action_encode(p,&local))return -1;
    uint64_t start=time_us();bool queued=false;
    for(unsigned budget=0;budget<UINT32_C(100000000);budget++){
        uint64_t now=time_us();
        if(clock_failed||now<start||now-start>=120000000)break;
        if(!queued){
            sl_result r=sl_cart_queue_action(&runtime.cart,p,sizeof p);
            if(r==SL_BAD)break;
            if(r==SL_OK)queued=true;
        }
        sl_input unused[2];
        if(sl_stadium_runtime_step(&runtime,now,unused)==SL_BAD){sl_retail_status=20+runtime.cart.error;return -1;}
        sl_action remote,pair[2];
        sl_result r=sl_stadium_runtime_take_action(&runtime,&remote);
        if(r==SL_BAD)break;
        if(r==SL_OK&&sl_action_gate_submit(&action_gate,&remote)==SL_BAD)break;
        r=sl_action_gate_take(&action_gate,pair);
        if(r==SL_BAD)break;
        if(r==SL_OK){
            if(!apply_choice(players[1-role],&pair[1-role]))break;
            return 0;
        }
    }
    sl_stadium_runtime_abort(&runtime);sl_retail_status=3;return -1;
}
static sl_result queue_terminal(unsigned type){
    sl_terminal m={runtime.game.lockstep.session,
       (uint64_t)sl_retail_outcome.digest_hi<<32|sl_retail_outcome.digest_lo,
       runtime.game.lockstep.next,(uint8_t)type,(uint8_t)runtime.game.player,(uint8_t)sl_retail_outcome.winner};
    uint8_t wire[SL_TERMINAL_SIZE];
    if(!sl_terminal_encode(wire,&m))return SL_BAD;
    return sl_cart_queue_terminal(&runtime.cart,wire,sizeof wire);
}
static bool queue_outcome(void){
    if(!sl_retail_outcome.ready||outcome_queued)return true;
    sl_result r=queue_terminal(SL_TERMINAL_OUTCOME);
    if(r==SL_OK)outcome_queued=true;
    return r!=SL_BAD;
}
int sl_retail_mark_end(void){
    if(!enabled)return sl_retail_status==STATUS_MARKER?0:-1;
    if(!sl_retail_outcome.ready||!runtime.started)return -1;
    uint64_t start=time_us();bool end_queued=false,confirmed=false;
    for(unsigned budget=0;budget<UINT32_C(30000000);budget++){
        uint64_t now=time_us();
        if(clock_failed||now<start||now-start>=30000000||!queue_outcome()){sl_retail_status=10;return -1;}
        if(outcome_queued&&!end_queued){
            sl_result r=queue_terminal(SL_TERMINAL_END);
            if(r==SL_BAD){sl_retail_status=11;return -1;}
            if(r==SL_OK)end_queued=true;
        }
        sl_input unused[2];
        if(sl_stadium_runtime_step(&runtime,now,unused)==SL_BAD){sl_retail_status=20+runtime.cart.error;return -1;}
        sl_terminal ack;
        sl_result v=sl_stadium_runtime_take_terminal(&runtime,&ack);
        if(v==SL_BAD)return -1;
        if(v==SL_OK){
            uint64_t digest=(uint64_t)sl_retail_outcome.digest_hi<<32|sl_retail_outcome.digest_lo;
            if(!end_queued||ack.digest!=digest||ack.winner!=sl_retail_outcome.winner||ack.frame!=runtime.game.lockstep.next)return -1;
            confirmed=true;
        }
        if(confirmed&&!runtime.cart.terminal_len&&!runtime.cart.tx_len&&!runtime.cart.ack_len&&runtime.cart.state==SL_CART_IDLE){
            sl_retail_outcome.ended=1;return 0;
        }
    }
    sl_stadium_runtime_abort(&runtime);sl_retail_status=3;return -1;
}
/* Called after original SI read and before processing raw OSContPad slots.
 * Inactive: no game mutation and no cartridge access.
 * Failure: terminal result; the assembly caller must never release a poll. */
int sl_retail_poll(volatile uint8_t *pads){
    if(!enabled)return sl_retail_status==STATUS_MARKER?0:-1;
    uint64_t start=time_us();
    if(clock_failed)return -1;
    if(!runtime.started){
        uint64_t session=(uint64_t)sl_retail_config.session_hi<<32|sl_retail_config.session_lo;
        if(sl_stadium_runtime_start(&runtime,session,sl_retail_config.role,sl_retail_pi_read,sl_retail_pi_write,0,start)!=SL_OK)return -1;
    }
    sl_input sample={(uint16_t)((uint16_t)pads[0]<<8|pads[1]),(int8_t)pads[2],(int8_t)pads[3]};
    if(sl_retail_outcome.ready)sample=(sl_input){0,0,0};
    if(battle_mode){
        if(!queue_outcome())return -1;
        for(unsigned i=0;i<64;i++){
            sl_input unused[2];uint64_t now=time_us();
            if(clock_failed||sl_stadium_runtime_step(&runtime,now,unused)==SL_BAD)return -1;
        }
        for(unsigned p=0;p<2;p++){
            unsigned i=6*p;bool local=p==runtime.game.player;
            pads[i]=local?(uint8_t)(sample.buttons>>8):0;
            pads[i+1]=local?(uint8_t)sample.buttons:0;
            pads[i+2]=local?(uint8_t)sample.x:0;
            pads[i+3]=local?(uint8_t)sample.y:0;
            pads[i+4]=0;
        }
        return 1;
    }
    if(pads[4]!=0||sl_stadium_runtime_poll(&runtime,sample,start)!=SL_OK)return -1;
    for(unsigned budget=0;budget<UINT32_C(1000000);budget++){
        sl_input pair[2];
        uint64_t now=time_us();
        if(clock_failed||!queue_outcome())break;
        sl_result r=sl_stadium_runtime_step(&runtime,now,pair);
        if(r==SL_BAD)break;
        if(r==SL_OK){
            for(unsigned p=0;p<2;p++){
                unsigned i=6*p;
                pads[i]=(uint8_t)(pair[p].buttons>>8);
                pads[i+1]=(uint8_t)pair[p].buttons;
                pads[i+2]=(uint8_t)pair[p].x;
                pads[i+3]=(uint8_t)pair[p].y;
                pads[i+4]=0;
            }
            return 1;
        }
    }
    sl_stadium_runtime_abort(&runtime);
    sl_retail_status=3;
    return -1;
}
