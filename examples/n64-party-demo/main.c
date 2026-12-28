/* Original four-port N64 game diagnostic, explicitly emulator-only.
 * SELFTEST has no cartridge I/O; GOPHER_USB uses the documented virtual
 * SC64 TCP bridge. No firmware or physical activation is authorized. */
#include <libdragon.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "party_game.h"

#if !defined(SL_PARTY_SELFTEST) && !defined(SL_PARTY_GOPHER_USB)
#error Select an explicit virtual test profile.
#endif
#if defined(SL_PARTY_SELFTEST) && defined(SL_PARTY_GOPHER_USB)
#error Profiles must be separate.
#endif
#ifndef PARTY_PORT
#error Specify virtual controller port 0 through 3.
#endif
#ifndef PARTY_SESSION
#define PARTY_SESSION UINT64_C(0)
#endif
#define PARTY_MASK 15u
#define PARTY_TICKS 32u
static sl_party_game state;
static unsigned status;
static uint32_t sample(unsigned t,unsigned p){
    const uint32_t buttons=(t+p)%3u==0?0x80000000u:0;
    const uint8_t x=(uint8_t)((int)((t*7u+p*13u)%161u)-80);
    const uint8_t y=(uint8_t)((int)((t*11u+p*17u)%161u)-80);
    return buttons|((uint32_t)x<<8)|y;
}
static void be32(uint8_t *p,uint32_t v){p[0]=(uint8_t)(v>>24);p[1]=(uint8_t)(v>>16);p[2]=(uint8_t)(v>>8);p[3]=(uint8_t)v;}
#ifndef SL_PARTY_HEADLESS
static void draw(void){
    surface_t *s=display_try_get();if(!s)return;
    uint32_t bg=graphics_make_color(12,21,35,255),fg=graphics_make_color(240,246,255,255);
    const uint32_t colors[4]={graphics_make_color(67,190,221,255),graphics_make_color(249,159,69,255),
        graphics_make_color(130,225,148,255),graphics_make_color(205,133,244,255)};
    graphics_fill_screen(s,bg);graphics_set_color(fg,bg);
    graphics_draw_text(s,12,12,"SUMMERLINK / PARTY");
    char label[48];snprintf(label,sizeof label,"VIRTUAL 4 PORTS / TICK %lu",(unsigned long)state.tick);
    graphics_draw_text(s,12,25,label);
    graphics_draw_box(s,12,40,296,1,fg);
    for(unsigned p=0;p<4;p++)if(state.mask&(1u<<p)) {
        int x=18+(int)state.x[p]*280/1024, y=50+(int)state.y[p]*145/1024;
        graphics_draw_box(s,x,y,10,10,colors[p]);
        snprintf(label,sizeof label,"P%u:%u",p+1,state.points[p]);graphics_set_color(colors[p],bg);
        graphics_draw_text(s,12+(int)p*76,215,label);
    }
    if(status==2){graphics_set_color(fg,bg);graphics_draw_text(s,12,200,"ALL TICKS APPLIED");}
    if(status==3){graphics_set_color(fg,bg);graphics_draw_text(s,12,200,"STOPPED");}
    display_show(s);
}
#else
static void draw(void){}
#endif
static void result(const char *kind){
    uint8_t raw[28];sl_party_game_snapshot(&state,raw);
    debugf("SLP1 N64 %s PORT %u TICKS %lu STATE ",kind,PARTY_PORT,(unsigned long)state.tick);
    for(unsigned i=0;i<sizeof raw;i++)debugf("%02x",raw[i]);
    debugf("\n");
}
#ifdef SL_PARTY_GOPHER_USB
#include <usb.h>
_Static_assert(PARTY_SESSION!=0,"An explicit fresh virtual game session is required");
enum { WIRE=48, OFFER=1, BUNDLE=2, RECEIPT=3, END=4, TERMINAL=5 };
static void header(uint8_t *wire,unsigned kind,unsigned tick){
    memset(wire,0,WIRE);memcpy(wire,"SLP4",4);wire[4]=(uint8_t)kind;
    wire[5]=PARTY_PORT;wire[6]=PARTY_MASK;
    const uint64_t sid=PARTY_SESSION;
    be32(wire+8,(uint32_t)(sid>>32));be32(wire+12,(uint32_t)sid);be32(wire+16,tick);
}
static bool matches(const uint8_t *wire,unsigned kind,unsigned tick){
    uint8_t expect[WIRE];header(expect,kind,tick);
    return memcmp(wire,expect,20)==0;
}
static void send(unsigned kind,unsigned tick,const uint8_t *payload,unsigned len){
    uint8_t wire[WIRE] __attribute__((aligned(16)));header(wire,kind,tick);
    memcpy(wire+20,payload,len);usb_write(DATATYPE_RAWBINARY,wire,WIRE);
}
static void virtual_usb(void){
    if(!usb_initialize()||usb_getcart()!=CART_SC64){status=3;return;}
    uint64_t until=get_ticks_us()+UINT64_C(30000000),next_send=0;
    unsigned tick=1;
    bool awaiting_end=false;
    // Repeated offers are immutable. Receipt and terminal messages contain
    // original C game state, not a copy from the host.
    while(status==1){
        uint64_t now=get_ticks_us();
        if(now>=until){status=3;break;}
        unsigned long h=usb_poll();
        if(h){
            uint8_t wire[WIRE] __attribute__((aligned(16)));
            if(USBHEADER_GETTYPE(h)!=DATATYPE_RAWBINARY||USBHEADER_GETSIZE(h)!=WIRE){status=3;break;}
            usb_read(wire,WIRE);
            if(!awaiting_end&&matches(wire,BUNDLE,tick)){
                const uint32_t local=sample(tick,PARTY_PORT);
                uint8_t own[4];be32(own,local);
                bool zero=true;for(unsigned i=36;i<WIRE;i++)if(wire[i])zero=false;
                if(!zero||memcmp(wire+20+4*PARTY_PORT,own,4)||!sl_party_game_step(&state,tick,wire+20)){status=3;break;}
                uint8_t snap[28];sl_party_game_snapshot(&state,snap);send(RECEIPT,tick,snap,sizeof snap);
                if(tick==PARTY_TICKS){awaiting_end=true;}else{tick++;}
                until=now+UINT64_C(5000000);next_send=0;
            }else if(awaiting_end&&matches(wire,END,tick)){
                bool zero=true;for(unsigned i=20;i<WIRE;i++)if(wire[i])zero=false;
                if(!zero){status=3;break;}
                uint8_t snap[28];sl_party_game_snapshot(&state,snap);send(TERMINAL,tick,snap,sizeof snap);
                result("USB");status=2;break;
            }else{status=3;break;}
        }else if(!awaiting_end&&now>=next_send){
            uint8_t own[4];be32(own,sample(tick,PARTY_PORT));send(OFFER,tick,own,sizeof own);
            next_send=now+UINT64_C(50000);
        }
        draw();
    }
}
#endif
int main(void){
    debug_init_isviewer();
#ifndef SL_PARTY_HEADLESS
    display_init(RESOLUTION_320x240,DEPTH_16_BPP,2,GAMMA_NONE,FILTERS_RESAMPLE);
#endif
    if(PARTY_PORT>=4||!sl_party_game_init(&state,PARTY_MASK)){status=3;for(;;)draw();}
    status=1;
#ifdef SL_PARTY_SELFTEST
    for(unsigned tick=1;tick<=PARTY_TICKS;tick++){
        uint8_t raw[16];for(unsigned p=0;p<4;p++)be32(raw+4*p,sample(tick,p));
        if(!sl_party_game_step(&state,tick,raw)){status=3;break;}
    }
    if(state.tick==PARTY_TICKS){result("SELFTEST");status=2;}
#else
    virtual_usb();
#endif
    if(status==3)debugf("SLP1 N64 VIRTUAL FAILURE PORT %u TICK %lu\n",PARTY_PORT,(unsigned long)state.tick);
    for(;;)draw();
}
