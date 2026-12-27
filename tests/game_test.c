#include "game.h"
#include "host.h"
#include "lan.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <sys/time.h>
#include <unistd.h>
static const uint8_t dev[]={18,1,0,2,0,0,0,64,3,4,0x14,0x60,0,9,1,2,3,1};
static const uint8_t cfg[]={9,2,32,0,1,1,0,0x80,250,9,4,0,0,2,0xff,0xff,0xff,0,
    7,5,0x81,2,64,0,0,7,5,0x02,2,64,0,0};
static uint64_t now;
static unsigned udp_delivered, omitted, blocked_ticks;
static const uint64_t sid=0xcafe1234ULL;
static void packet(sl_host *h,const uint8_t *p,size_t n) {
    while(n) {
        uint8_t usb[64]={0x20,0x60};
        size_t take=n>62?62:n; memcpy(usb+2,p,take);
        assert(sl_host_in(h,h->epoch,now,usb,take+2)==SL_OK);
        p+=take; n-=take;
    }
}
static void cart(sl_host *h,const uint8_t *p,size_t n) {
    assert(n<=SL_UDP_MAX || n==SL_APP_HEADER);
    uint8_t pkt[12+SL_APP_WIRE]={'P','K','T','U',0,0,0,(uint8_t)(4+n),2,0,0,(uint8_t)n};
    memcpy(pkt+12,p,n); packet(h,pkt,12+n);
}
static sl_input sample(unsigned player,uint32_t frame);
static void open_host(sl_host *h,unsigned player) {
    sl_host_init(h); assert(sl_host_attach(h,dev,sizeof dev,cfg,sizeof cfg,now,100)==SL_OK);
    while(h->state==SL_HOST_RESET) {
        sl_hs_op op; assert(sl_host_control_next(h,h->epoch,now,&op)==SL_OK);
        uint8_t status[]={h->handshake.state==SL_HS_WAIT_HIGH?0x20:0,0x60};
        assert(sl_host_control_done(h,h->epoch,op.token,now,true,op.length?status:NULL,op.length)==SL_OK);
        ++now;
    }
    const uint8_t *p; size_t n; uint64_t token;
    assert(sl_host_next_out(h,h->epoch,now,100,&token,&p,&n)==SL_OK && p[3]=='v');
    assert(sl_host_out_done(h,h->epoch,token,now,true,n)==SL_OK);
    uint8_t id[]={'C','M','P','v',0,0,0,4,'S','C','v','2'}; packet(h,id,sizeof id);
    assert(sl_host_next_out(h,h->epoch,now,100,&token,&p,&n)==SL_OK && p[3]=='V');
    uint8_t ver[]={'C','M','P','V',0,0,0,8,0,2,0,0,0,0,0,1}; packet(h,ver,sizeof ver);
    assert(sl_host_out_done(h,h->epoch,token,now,true,n)==SL_OK);
    assert(sl_host_prepare_game(h,sid,2,player)==SL_OK);
    assert(!sl_host_game_ready(h) && sl_host_arm_game(h,sid,2,player)==SL_BAD);
    uint8_t initial[SL_UDP_MAX];sl_input in=sample(player,0);
    size_t len=sl_encode(initial,sid+1,player,0,&in,1);
    cart(h,initial,len); assert(!sl_host_game_ready(h));
    len=sl_encode(initial,sid,1-player,0,&in,1);
    cart(h,initial,len); assert(!sl_host_game_ready(h));
    len=sl_encode(initial,sid,player,1,&in,1);
    cart(h,initial,len); assert(!sl_host_game_ready(h));
    len=sl_encode(initial,sid,player,0,&in,1);
    cart(h,initial,len); assert(sl_host_game_ready(h));
    assert(sl_host_arm_game(h,sid,2,player)==SL_OK);
}
static int udp(struct sockaddr_in *addr) {
    int fd=socket(AF_INET,SOCK_DGRAM,0); assert(fd>=0);
    struct timeval timeout={.tv_sec=2}; assert(setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof timeout)==0);
    *addr=(struct sockaddr_in){.sin_family=AF_INET,.sin_addr.s_addr=htonl(INADDR_LOOPBACK)};
    assert(bind(fd,(struct sockaddr *)addr,sizeof *addr)==0);
    socklen_t len=sizeof *addr; assert(getsockname(fd,(struct sockaddr *)addr,&len)==0); return fd;
}
static void remote(sl_host *host,sl_game *game,const uint8_t *p,size_t n) {
    assert(sl_host_queue_app(host,p,n)==SL_OK);
    const uint8_t *wire; uint64_t token; size_t len;
    assert(sl_host_next_out(host,host->epoch,now,100,&token,&wire,&len)==SL_OK && wire[3]=='U');
    uint8_t ack[SL_APP_HEADER]; assert(sl_game_remote(game,wire+12,len-12,ack)==SL_OK);
    assert(sl_host_out_done(host,host->epoch,token,now,true,len)==SL_OK);
    assert(host->app.status==SL_APP_PENDING);
    cart(host,ack,sizeof ack); assert(host->app.status==SL_APP_IDLE);
}
static sl_input sample(unsigned player,uint32_t frame) {
    return (sl_input){(uint16_t)(frame*17+player*103),(int8_t)(frame%75),(int8_t)(-(int)(frame%85))};
}
int main(void) {
    sl_host host[2]; sl_game game[2]; sl_lan lan[2]; struct sockaddr_in addr[2]; int fd[]={udp(&addr[0]),udp(&addr[1])};
    for(unsigned p=0;p<2;p++) { open_host(&host[p],p); assert(sl_game_init(&game[p],sid,p)==SL_OK); assert(sl_lan_init(&lan[p],sid,p,now)==SL_OK); }
    uint64_t digest[2]={0};
    for(uint32_t tick=0;tick<2048;tick++) {
        uint8_t wire[2][SL_UDP_MAX]; size_t len[2];
        for(unsigned p=0;p<2;p++) {
            sl_input in=sample(p,tick); assert(sl_game_capture(&game[p],in)==SL_OK);
            assert(sl_game_capture(&game[p],(sl_input){0})==SL_WAIT);
            len[p]=sl_game_inputs(&game[p],wire[p]); assert(len[p]);
            cart(&host[p],wire[p],len[p]); assert(sl_host_take_input(&host[p],wire[p],&len[p])==SL_OK);
            assert(sl_host_take_input(&host[p],wire[p],&len[p])==SL_WAIT);
        }
        for(unsigned p=0;p<2;p++) {
            unsigned peer=1-p; uint8_t incoming[SL_UDP_MAX];
            if((tick+p)%3==0) { /* Simulate loss: game must not invent missing input. */
                omitted++; assert(sl_game_tick(&game[peer],(sl_input[2]){{0}})==SL_WAIT); blocked_ticks++;
                len[p]=sl_game_inputs(&game[p],wire[p]); assert(len[p]); cart(&host[p],wire[p],len[p]);
                assert(sl_host_take_input(&host[p],wire[p],&len[p])==SL_OK);
            }
            assert(sendto(fd[p],wire[p],len[p],0,(struct sockaddr *)&addr[peer],sizeof addr[peer])==(ssize_t)len[p]);
            assert(recv(fd[peer],incoming,sizeof incoming,0)==(ssize_t)len[p]); udp_delivered++;
            assert(sl_lan_receive(&lan[peer],incoming,len[p],now)==SL_OK);
            size_t coalesced; assert(sl_lan_next(&lan[peer],now,100,incoming,&coalesced)==SL_OK);
            remote(&host[peer],&game[peer],incoming,coalesced); sl_lan_sent(&lan[peer],now);
        }
        for(unsigned p=0;p<2;p++) {
            sl_input pair[2]; assert(sl_game_tick(&game[p],pair)==SL_OK);
            for(unsigned j=0;j<2;j++) {
                sl_input expected=sample(j,tick);
                assert(pair[j].buttons==expected.buttons && pair[j].x==expected.x && pair[j].y==expected.y);
                digest[p]=digest[p]*131+pair[j].buttons+(uint8_t)pair[j].x+(uint8_t)pair[j].y;
            }
        }
        ++now;
    }
    assert(digest[0]==digest[1] && game[0].lockstep.next==2048 && game[1].lockstep.next==2048);
    printf("Cooperative game ticks per peer: 2048; UDP deliveries: %u; omitted sends / blocked ticks: %u / %u; digest: %016llx\n",
        udp_delivered,omitted,blocked_ticks,(unsigned long long)digest[0]);
    close(fd[0]);close(fd[1]);puts("PASS");return 0;
}
