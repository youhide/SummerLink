#include "party_game.h"
#include <string.h>

bool sl_party_game_init(sl_party_game *game, uint8_t mask) {
    if (!game) return false;
    memset(game,0,sizeof *game);
    unsigned count=0;
    for(unsigned p=0;p<4;p++) count+=(mask>>p)&1u;
    if ((mask&0xf0u)||count<2) { game->failed=true;return false; }
    game->mask=mask;
    for(unsigned p=0;p<4;p++) if(mask&(1u<<p)) {
        game->x[p]=(uint16_t)(128u*p+64u);
        game->y[p]=(uint16_t)(64u*p+128u);
    }
    return true;
}
static int axis(uint8_t raw) { return raw<128u?(int)raw:(int)raw-256; }
bool sl_party_game_step(sl_party_game *game,uint32_t tick,const uint8_t ports[16]) {
    if(!game||game->failed)return false;
    if(!ports||game->tick==UINT32_MAX||tick!=game->tick+1u) {game->failed=true;return false;}
    // Validate all unowned ports before mutating any game state.
    for(unsigned p=0;p<4;p++)if(!(game->mask&(1u<<p))) {
        if(ports[4*p]||ports[4*p+1]||ports[4*p+2]||ports[4*p+3]) {game->failed=true;return false;}
    }
    for(unsigned p=0;p<4;p++)if(game->mask&(1u<<p)) {
        game->x[p]=(uint16_t)(((int)game->x[p]+axis(ports[4*p+2])+1024)%1024);
        game->y[p]=(uint16_t)(((int)game->y[p]+axis(ports[4*p+3])+1024)%1024);
        if((ports[4*p]&0x80u)&&game->points[p]<UINT16_MAX)game->points[p]++;
    }
    game->tick=tick;return true;
}
static void be16(uint8_t *out,uint16_t v){out[0]=(uint8_t)(v>>8);out[1]=(uint8_t)v;}
void sl_party_game_snapshot(const sl_party_game *game,uint8_t out[28]) {
    out[0]=(uint8_t)(game->tick>>24);out[1]=(uint8_t)(game->tick>>16);
    out[2]=(uint8_t)(game->tick>>8);out[3]=(uint8_t)game->tick;
    for(unsigned p=0;p<4;p++){
        be16(out+4+6*p,game->x[p]);be16(out+6+6*p,game->y[p]);be16(out+8+6*p,game->points[p]);
    }
}
