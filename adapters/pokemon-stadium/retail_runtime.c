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
static bool enabled,clock_failed;
static uint32_t last_count,fraction;
static uint64_t elapsed_us;
volatile uint32_t sl_retail_status __attribute__((section(".sl_status"),used));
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
    enabled=false;clock_failed=false;elapsed_us=0;fraction=0;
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
    *(volatile uint32_t*)UINT32_C(0x800005b0)=1;
    enabled=true;sl_retail_status=2;
    *(volatile uint32_t*)UINT32_C(0x800005b4)=STATUS_MARKER;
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
    if(pads[4]!=0||sl_stadium_runtime_poll(&runtime,sample,start)!=SL_OK)return -1;
    for(unsigned budget=0;budget<UINT32_C(1000000);budget++){
        sl_input pair[2];
        uint64_t now=time_us();
        if(clock_failed)break;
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
