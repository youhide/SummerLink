#include "summerlink.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <unistd.h>

static unsigned frames, checks;
static bool on_frame(void *ctx, sl_kind k, uint8_t id,const uint8_t *p,size_t n) {
    (void)ctx; (void)p;
    if (k==SL_CMP) assert((id=='v' && n==4) || (id=='V' && n==8));
    else if (k==SL_ERR) assert(id=='V' && n==0);
    else assert(k==SL_PKT && id=='U' && n==6);
    ++frames; return true;
}
static void transport(void) {
    const uint8_t response[]={'P','K','T','U',0,0,0,6,42,0,0,2,1,2,'C','M','P','v',0,0,0,4,'S','C','v','2'};
    for (size_t cut=0;cut<=sizeof response;++cut) {
        sl_stream s; uint8_t cmd[12]; sl_reset(&s);
        assert(sl_query(&s,'v',cmd)==SL_OK);
        assert(!memcmp(cmd,"CMDv",4)); assert(!memcmp(cmd+4,(uint8_t[8]){0},8));
        assert(sl_query(&s,'V',cmd)==SL_WAIT);
        assert(sl_feed(&s,response,cut,on_frame,NULL)==SL_OK);
        assert(sl_feed(&s,response+cut,sizeof response-cut,on_frame,NULL)==SL_OK);
        assert(!s.active); checks++;
    }
    sl_stream s; uint8_t cmd[12]; sl_reset(&s);
    assert(sl_query(&s,'v',cmd)==SL_OK);
    uint8_t pkt[32]={0x20,0x60};
    memcpy(pkt+2,response,14); pkt[16]=0x20; pkt[17]=0x60; memcpy(pkt+18,response+14,12);
    assert(sl_ftdi_in(&s,pkt,30,16,on_frame,NULL)==SL_OK && !s.active);
    assert(sl_ftdi_in(&s,pkt,2,16,on_frame,NULL)==SL_OK);
    assert(sl_ftdi_in(&s,pkt,1,16,on_frame,NULL)==SL_BAD);
    assert(sl_query(&s,'v',cmd)==SL_BAD);
    sl_reset(&s); assert(sl_query(&s,'R',cmd)==SL_BAD);
    assert(sl_query(&s,'V',cmd)==SL_OK);
    assert(sl_feed(&s,(uint8_t[]){'C','M','P','V',0,0,0,8,0,1,0,0,0,0,0,1},16,on_frame,NULL)==SL_OK && !s.active);
    assert(sl_query(&s,'V',cmd)==SL_OK);
    assert(sl_feed(&s,(uint8_t[]){'E','R','R','V',0,0,0,0},8,on_frame,NULL)==SL_OK && !s.active);
    assert(sl_query(&s,'v',cmd)==SL_OK);
    assert(sl_feed(&s,(uint8_t[]){'C','M','P','V',0,0,0,0},8,on_frame,NULL)==SL_BAD);
    sl_reset(&s);
    assert(sl_feed(&s,(uint8_t[]){'C','M','P','v',0,0,3,0},8,on_frame,NULL)==SL_BAD);
    sl_reset(&s); assert(sl_query(&s,'v',cmd)==SL_OK); sl_timeout(&s);
    assert(sl_feed(&s,response,sizeof response,on_frame,NULL)==SL_BAD);
    sl_reset(&s); assert(sl_feed(&s,response+14,12,on_frame,NULL)==SL_BAD);
    sl_reset(&s); assert(sl_feed(&s,(uint8_t[]){'P','K','T','U',0,0,0,4,42,0,0,1},12,on_frame,NULL)==SL_BAD);
}
static sl_input input(unsigned player,uint32_t frame) {
    return (sl_input){(uint16_t)(frame*19+player*103),(int8_t)(frame%61),(int8_t)(-(int)(frame%91))};
}
static int endpoint(struct sockaddr_in *addr) {
    int fd=socket(AF_INET,SOCK_DGRAM,0); assert(fd>=0);
    struct timeval timeout={.tv_sec=2}; assert(setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof timeout)==0);
    *addr=(struct sockaddr_in){.sin_family=AF_INET,.sin_addr.s_addr=htonl(INADDR_LOOPBACK)};
    assert(bind(fd,(struct sockaddr *)addr,sizeof *addr)==0);
    socklen_t len=sizeof *addr; assert(getsockname(fd,(struct sockaddr *)addr,&len)==0); return fd;
}
static unsigned sent, dropped, duplicates, stalls;
static void deliver_udp(int from,int to,struct sockaddr_in *dest,sl_lockstep *s,unsigned player,uint32_t first,size_t n) {
    uint8_t packet[SL_UDP_MAX]; sl_input in[SL_WINDOW];
    for(size_t i=0;i<n;i++) in[i]=input(player,first+(uint32_t)i);
    size_t len=sl_encode(packet,s->session,player,first,in,n); assert(len);
    assert(sendto(from,packet,len,0,(struct sockaddr *)dest,sizeof *dest)==(ssize_t)len);
    uint8_t readback[SL_UDP_MAX]; assert(recv(to,readback,sizeof readback,0)==(ssize_t)len);
    assert(sl_receive(s,player,readback,len)==SL_OK); sent++;
}
static void netplay(void) {
    struct sockaddr_in addr[2]; int fd[]={endpoint(&addr[0]),endpoint(&addr[1])};
    sl_lockstep a[2]; uint64_t hash[2]={0,0};
    for(unsigned p=0;p<2;p++) sl_lockstep_init(&a[p],0x123456789abcdefULL);
    for(uint32_t base=0;base<4096;base+=SL_WINDOW) {
        for(unsigned p=0;p<2;p++) for(unsigned i=0;i<SL_WINDOW;i++)
            assert(sl_put(&a[p],p,base+i,input(p,base+i))==SL_OK);
        for(unsigned p=0;p<2;p++) {
            unsigned peer=1-p; sl_input out[2];
            /* Intentionally omit the first packet; deliver newer input first. */
            dropped++;
            deliver_udp(fd[peer],fd[p],&addr[p],&a[p],peer,base+4,4);
            assert(sl_take(&a[p],out)==SL_WAIT); stalls++;
            deliver_udp(fd[peer],fd[p],&addr[p],&a[p],peer,base,SL_WINDOW);
            deliver_udp(fd[peer],fd[p],&addr[p],&a[p],peer,base+4,4); duplicates++;
            for(unsigned i=0;i<SL_WINDOW;i++) {
                assert(sl_take(&a[p],out)==SL_OK);
                for(unsigned j=0;j<2;j++) {
                    sl_input x=input(j,base+i); assert(out[j].buttons==x.buttons && out[j].x==x.x && out[j].y==x.y);
                    hash[p]=hash[p]*131+out[j].buttons+(uint8_t)out[j].x+(uint8_t)out[j].y;
                }
            }
        }
    }
    assert(hash[0]==hash[1]); assert(a[0].next==4096 && a[1].next==4096);
    uint8_t wire[SL_UDP_MAX]; sl_input in=input(1,4096);
    size_t len=sl_encode(wire,99,1,4096,&in,1);
    assert(sl_receive(&a[0],1,wire,len)==SL_STALE);
    assert(sl_receive(&a[0],1,wire,len-1)==SL_BAD);
    assert(sl_put(&a[0],1,4104,in)==SL_WAIT);
    assert(sl_put(&a[0],1,4095,in)==SL_STALE);
    assert(sl_put(&a[0],1,4096,in)==SL_OK);
    in.buttons^=1; assert(sl_put(&a[0],1,4096,in)==SL_CONFLICT);
    assert(sl_take(&a[0],(sl_input[2]){{0}})==SL_BAD);
    close(fd[0]); close(fd[1]);
    printf("UDP frames per peer: 4096; delivered datagrams: %u; omitted: %u; duplicate: %u; stalls: %u; digest: %016llx\n",sent,dropped,duplicates,stalls,(unsigned long long)hash[0]);
}
int main(void) {
    transport(); printf("Stream split positions: %u; delivered mock frames: %u\n",checks,frames); netplay(); puts("PASS"); return 0;
}
