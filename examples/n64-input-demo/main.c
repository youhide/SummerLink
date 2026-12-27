#include <libdragon.h>
#include <usb.h>
#include <stdio.h>
#include <inttypes.h>
#include "game.h"

#ifndef SUMMERLINK_PLAYER
#define SUMMERLINK_PLAYER 0
#endif
#ifndef SUMMERLINK_SESSION
#define SUMMERLINK_SESSION 0xcafe1234ULL
#endif
static sl_game game;
static int x[2]={20,60},y[2]={10,10};
static int bounded(int n,int high) { return n<0?0:(n>high?high:n); }
static void draw(bool waiting) {
    console_clear();
    printf("SUMMERLINK  |  COOPERATIVE INPUT DEMO\n");
    printf("Player %u  |  tick %" PRIu32 "\n",game.player,game.lockstep.next);
    printf("%s\n",game.failed?"Session failed: stop and reconcile":waiting?"Waiting for peer input":"Both inputs confirmed");
    printf("P1: (%d,%d)  P2: (%d,%d)\n\n",x[0],y[0],x[1],y[1]);
    for(int row=0;row<10;row++) {
        for(int col=0;col<20;col++) {
            bool a=x[0]/4==col && y[0]/4==row,b=x[1]/4==col && y[1]/4==row;
            putchar(a&&b?'*':a?'1':b?'2':'.');
        }
        putchar('\n');
    }
    console_render();
}
int main(void) {
    console_init(); console_set_render_mode(RENDER_MANUAL);
    joypad_init();
    if(!usb_initialize() || usb_getcart()!=CART_SC64 ||
       sl_game_init(&game,SUMMERLINK_SESSION,SUMMERLINK_PLAYER)!=SL_OK) {
        printf("SummerCart64 USB initialization failed.\n"); console_render();
        for(;;) {}
    }
    for(;;) {
        if(game.failed) {draw(true);continue;}
        /* Poll the cooperative bridge envelope before attempting outbound
           messages; libdragon USB does not write while data is unread. */
        unsigned long header=usb_poll();
        if(header) {
            size_t n=USBHEADER_GETSIZE(header);
            if(USBHEADER_GETTYPE(header)==DATATYPE_RAWBINARY && n>=SL_APP_HEADER && n<=SL_APP_WIRE) {
                uint8_t wire[SL_APP_WIRE],ack[SL_APP_HEADER];
                usb_read(wire,(int)n); usb_purge();
                sl_result r=sl_game_remote(&game,wire,n,ack);
                if(r==SL_OK) {
                    usb_write(DATATYPE_RAWBINARY,ack,sizeof ack);
                    if(usb_timedout()) game.failed=true; /* ACK delivery uncertain. */
                }
                else if(r==SL_BAD || r==SL_CONFLICT) game.failed=true;
            } else usb_purge();
        }
        joypad_poll();
        joypad_inputs_t in=joypad_get_inputs(JOYPAD_PORT_1);
        (void)sl_game_capture(&game,(sl_input){in.btn.raw,in.stick_x,in.stick_y});
        uint8_t wire[SL_UDP_MAX]; size_t n=sl_game_inputs(&game,wire);
        if(n) usb_write(DATATYPE_RAWBINARY,wire,(int)n);
        sl_input pair[2]; sl_result r=sl_game_tick(&game,pair);
        if(r==SL_OK) {
            for(unsigned p=0;p<2;p++) {
                x[p]=bounded(x[p]+pair[p].x/16,79);
                y[p]=bounded(y[p]-pair[p].y/16,39);
            }
        } else if(r==SL_BAD || r==SL_CONFLICT) game.failed=true;
        draw(r!=SL_OK);
    }
}
