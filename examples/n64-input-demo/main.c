#include <libdragon.h>
#include <stdio.h>
#include <inttypes.h>
#include "cart.h"
#include "input_hook.h"

#ifndef SUMMERLINK_PLAYER
#define SUMMERLINK_PLAYER 0
#endif
#ifndef SUMMERLINK_SESSION
#define SUMMERLINK_SESSION 0xcafe1234ULL
#endif
#ifndef SUMMERLINK_LOOKAHEAD
#define SUMMERLINK_LOOKAHEAD 2
#endif
static sl_game game;
static sl_cart cart;
static sl_pacer pacer;
static sl_input_hook hook;
static int x[2]={80,240},y[2]={120,120};
static bool waiting=true;
static int bounded(int n,int lo,int hi) {return n<lo?lo:(n>hi?hi:n);}
static bool pi_rd(void *ctx,uint32_t address,uint32_t *out) {
    (void)ctx;
    *out=io_read(address);return true;
}
static bool pi_wr(void *ctx,uint32_t address,uint32_t value) {
    (void)ctx;
    io_write(address,value);return true;
}
static void draw(void) {
    surface_t *surface=display_try_get();
    if(!surface)return;
    uint32_t dark=graphics_make_color(16,26,43,255),white=graphics_make_color(235,240,255,255);
    uint32_t cyan=graphics_make_color(72,210,209,255),orange=graphics_make_color(255,167,83,255);
    graphics_fill_screen(surface,dark);
    graphics_set_color(white,dark);
    graphics_draw_text(surface,12,12,"SUMMERLINK " SL_PROTOCOL_LABEL);
    char text[48];
    snprintf(text,sizeof text,"P%u  tick %" PRIu32,game.player+1,game.lockstep.next);
    graphics_draw_text(surface,12,28,text);
    graphics_draw_text(surface,12,44,game.failed||cart.state==SL_CART_FAILED?
        "STOPPED - restart session":!cart.ident?"Checking SummerCart64":waiting?"Buffering peer input":"Inputs confirmed");
    if(cart.state==SL_CART_FAILED) {
        snprintf(text,sizeof text,"Cartridge error: %u",(unsigned)cart.error);
        graphics_draw_text(surface,12,58,text);
    }
    graphics_draw_box(surface,10,74,300,2,white);
    graphics_draw_box(surface,x[0]-5,y[0]-5,11,11,cyan);
    graphics_draw_box(surface,x[1]-5,y[1]-5,11,11,orange);
    graphics_draw_text(surface,12,218,"P1 cyan  /  P2 orange");
    display_show(surface);
}
int main(void) {
    display_init(RESOLUTION_320x240,DEPTH_16_BPP,3,GAMMA_NONE,FILTERS_RESAMPLE);
    joypad_init();
    uint64_t now=get_ticks_us(),next_send=now;
    if(sl_game_init(&game,SUMMERLINK_SESSION,SUMMERLINK_PLAYER)!=SL_OK ||
       sl_pacer_init(&pacer,16667,SUMMERLINK_LOOKAHEAD,now)!=SL_OK) game.failed=true;
    /* This original demo is exclusively for SC64 and owns the two small BRAM
       protocol buffers while running. Do not mix with the libdragon USB helper,
       SD/flash commands, external PI clients or cartridge debug services. */
    sl_cart_init(&cart,pi_rd,pi_wr,NULL,now);
    sl_input_hook_init(&hook);
    for(;;) {
        now=get_ticks_us();
        if(!game.failed && cart.state!=SL_CART_FAILED) {
            /* Bound device work per iteration; no wait loop on cartridge busy.
               PI word accesses themselves use the platform's synchronous bus API. */
            for(unsigned i=0;i<8;i++) {
                sl_result r=sl_cart_step(&cart,now);
                if(r!=SL_OK)break;
            }
            uint8_t packet[SL_CART_PAYLOAD];size_t len;
            sl_result r=sl_cart_take(&cart,packet,&len);
            if(r==SL_OK) {
                uint8_t ack[SL_APP_HEADER];
                r=sl_game_remote(&game,packet,len,ack);
                if(r!=SL_OK || sl_cart_queue_ack(&cart,ack,sizeof ack)!=SL_OK)game.failed=true;
            } else if(r==SL_BAD) game.failed=true;
            if(!game.failed && sl_pacer_sample_due(&pacer,now)) {
                joypad_poll();joypad_inputs_t in=joypad_get_inputs(JOYPAD_PORT_1);
                r=sl_game_capture_next(&game,(sl_input){in.btn.raw,in.stick_x,in.stick_y});
                if(r!=SL_OK && r!=SL_WAIT)game.failed=true;
            }
            if(pacer.failed)game.failed=true;
            if(!game.failed && now>=next_send) {
                next_send=now+8000;
                uint8_t wire[SL_UDP_MAX];size_t n=sl_game_inputs(&game,wire);
                if(n && sl_cart_queue_input(&cart,wire,n)!=SL_OK)game.failed=true;
            }
            if(!game.failed) {
                r=sl_input_hook_begin(&hook,&pacer,&game,now);
                if(r==SL_OK) {
                    for(unsigned p=0;p<2;p++) {
                        sl_input input;
                        if(sl_input_hook_read(&hook,p,&input)!=SL_OK) {game.failed=true;break;}
                        x[p]=bounded(x[p]+input.x/16,17,302);
                        y[p]=bounded(y[p]-input.y/16,86,206);
                    }
                    if(sl_input_hook_end(&hook)!=SL_OK)game.failed=true;
                    waiting=false;
                } else if(r==SL_WAIT)waiting=true;
                else game.failed=true;
            }
        }
        draw();
    }
}
