#include "game.h"
#include <string.h>
sl_result sl_game_init(sl_game *g,uint64_t session,unsigned player) {
    if(!session || player>1) return SL_BAD;
    memset(g,0,sizeof *g); sl_lockstep_init(&g->lockstep,session);
    sl_app_receiver_init(&g->control,session); g->player=player; return SL_OK;
}
sl_result sl_game_capture(sl_game *g,sl_input input) {
    if(g->failed || g->lockstep.failed || g->lockstep.next==UINT32_MAX) return SL_BAD;
    uint32_t frame=g->lockstep.next;
    if(g->has_input && g->captured==frame) return SL_WAIT;
    sl_result r=sl_put(&g->lockstep,g->player,frame,input);
    if(r!=SL_OK) { g->failed=true; return SL_BAD; }
    g->history[frame%SL_WINDOW]=input; g->captured=frame; g->has_input=true; return SL_OK;
}
size_t sl_game_inputs(const sl_game *g,uint8_t out[SL_UDP_MAX]) {
    if(g->failed || g->lockstep.failed || !g->has_input) return 0;
    uint32_t count=g->captured<SL_WINDOW-1?g->captured+1:SL_WINDOW;
    uint32_t first=g->captured-count+1; sl_input input[SL_WINDOW];
    for(uint32_t i=0;i<count;i++) input[i]=g->history[(first+i)%SL_WINDOW];
    return sl_encode(out,g->lockstep.session,g->player,first,input,count);
}
static bool receive_inputs(void *ctx,const uint8_t *p,size_t n) {
    sl_game *g=ctx;
    return sl_receive(&g->lockstep,1-g->player,p,n)==SL_OK;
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
