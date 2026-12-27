#include "game.h"
#include <string.h>
_Static_assert((unsigned)SL_UDP_MAX<=(unsigned)SL_APP_MAX,"input window fits application envelope");
sl_result sl_game_init(sl_game *g,uint64_t session,unsigned player) {
    if(!session || player>1) return SL_BAD;
    memset(g,0,sizeof *g); sl_lockstep_init(&g->lockstep,session);
    sl_app_receiver_init(&g->control,session); g->player=player; return SL_OK;
}
sl_result sl_game_capture(sl_game *g,sl_input input) {
    if(g->failed || g->lockstep.failed || g->lockstep.next==UINT32_MAX) return SL_BAD;
    uint32_t frame=g->lockstep.next;
    if(g->has_input && g->captured>=frame) return SL_WAIT;
    if(frame>=g->remote_next && frame-g->remote_next>=SL_WINDOW)return SL_WAIT;
    sl_result r=sl_put(&g->lockstep,g->player,frame,input);
    if(r!=SL_OK) { g->failed=true; return SL_BAD; }
    g->history[frame%SL_WINDOW]=input; g->captured=frame; g->has_input=true; return SL_OK;
}
sl_result sl_game_capture_next(sl_game *g,sl_input input) {
    if(g->failed || g->lockstep.failed || g->lockstep.next==UINT32_MAX ||
       (g->has_input && g->captured==UINT32_MAX-1)) return SL_BAD;
    uint32_t frame=g->has_input?g->captured+1:g->lockstep.next;
    /* Retain every sample the peer has not cumulatively consumed. */
    if(frame>=g->remote_next && frame-g->remote_next>=SL_WINDOW)return SL_WAIT;
    sl_result r=sl_put(&g->lockstep,g->player,frame,input);
    if(r!=SL_OK) return r;
    g->history[frame%SL_WINDOW]=input;g->captured=frame;g->has_input=true;
    return SL_OK;
}
sl_result sl_game_tick_delayed(sl_game *g,unsigned delay,sl_input out[2]) {
    if(g->failed || g->lockstep.failed || g->lockstep.next==UINT32_MAX || delay>=SL_WINDOW) return SL_BAD;
    if(!g->has_input || g->captured<g->lockstep.next || g->captured-g->lockstep.next<delay)
        return SL_WAIT;
    return sl_take(&g->lockstep,out);
}
size_t sl_game_inputs(sl_game *g,uint8_t out[SL_UDP_MAX]) {
    if(g->failed || g->lockstep.failed || !g->has_input) return 0;
    uint32_t count=g->captured<SL_WINDOW-1?g->captured+1:SL_WINDOW;
    uint32_t first=g->captured-count+1; sl_input input[SL_WINDOW];
    for(uint32_t i=0;i<count;i++) input[i]=g->history[(first+i)%SL_WINDOW];
    size_t len=sl_encode_progress(out,g->lockstep.session,g->player,first,g->lockstep.next,input,count);
    if(len && g->captured+1>g->offered_next)g->offered_next=g->captured+1;
    return len;
}
static bool receive_inputs(void *ctx,const uint8_t *p,size_t n) {
    sl_game *g=ctx;
    sl_input_packet decoded;
    if(sl_decode_inputs(g->lockstep.session,1-g->player,p,n,&decoded)!=SL_OK)return false;
    uint32_t offered=g->offered_next;
    /* A peer cannot acknowledge consumption of a local frame never offered.
       Old reordered progress never rolls our cumulative bound backward. */
    if(decoded.progress>offered)return false;
    if(sl_receive(&g->lockstep,1-g->player,p,n)!=SL_OK)return false;
    if(decoded.progress>g->remote_next)g->remote_next=decoded.progress;
    return true;
}
sl_result sl_game_remote(sl_game *g,const uint8_t *p,size_t n,uint8_t ack[SL_APP_HEADER]) {
    if(g->failed || g->lockstep.failed) return SL_BAD;
    sl_result r=sl_app_receive(&g->control,p,n,receive_inputs,g,ack);
    if(g->control.failed || g->lockstep.failed) g->failed=true;
    return r;
}
sl_result sl_game_tick(sl_game *g,sl_input out[2]) {
    if(g->failed) return SL_BAD;
    return sl_take(&g->lockstep,out);
}
