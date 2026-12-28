#include "host.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
/* Synthetic descriptor fixture, not taken from a connected device. */
static const uint8_t device[]={18,1,0,2,0,0,0,64,3,4,0x14,0x60,0,9,1,2,3,1};
static const uint8_t config[]={9,2,32,0,1,1,0,0x80,250,
    9,4,0,0,2,0xff,0xff,0xff,0,
    7,5,0x85,2,64,0,0,
    7,5,0x03,2,64,0,0};
static unsigned rejected, probe_commands, app_messages, ft_packets, stale_events;
static void bad(const uint8_t *d,size_t dn,const uint8_t *c,size_t cn) {
    sl_usb_device found={.bulk_in=0xff};
    assert(sl_usb_describe(d,dn,c,cn,&found)==SL_BAD && found.bulk_in==0xff); ++rejected;
}
static void descriptors(void) {
    sl_usb_device found;
    assert(sl_usb_describe(device,sizeof device,config,sizeof config,&found)==SL_OK);
    assert(found.bulk_in==0x85 && found.bulk_out==0x03 && found.in_mps==64 && found.out_mps==64 && found.control_index==1);
    for(size_t i=0;i<sizeof device;i++) bad(device,i,config,sizeof config);
    for(size_t i=0;i<sizeof config;i++) bad(device,sizeof device,config,i);
    uint8_t d[sizeof device],c[sizeof config];
    memcpy(d,device,sizeof d); d[8]=0; bad(d,sizeof d,config,sizeof config);
    const uint8_t mutations[][2]={{0,8},{1,1},{2,31},{4,2},{5,0},{9,0},{9,10},{10,5},{11,1},{12,1},{13,1},{13,3},
         {14,0xfe},{18,0},{19,4},{20,0x80},{20,0x95},{21,3},{22,7},{22,0},{23,2},{25,8},{27,0x86},{28,0}};
    /* Invalid lengths, interface class, endpoint direction/type and packet size. */
    for(size_t i=0;i<sizeof mutations/sizeof mutations[0];++i) {
        memcpy(c,config,sizeof c); c[mutations[i][0]]=mutations[i][1]; bad(device,sizeof device,c,sizeof c);
    }
    /* Explore descriptor-selected packet size and endpoint numbers. */
    memcpy(c,config,sizeof c); c[20]=0x82; c[22]=16; c[27]=0x07; c[29]=32;
    assert(sl_usb_describe(device,sizeof device,c,sizeof c,&found)==SL_OK);
    assert(found.bulk_in==0x82 && found.bulk_out==0x07 && found.in_mps==16 && found.out_mps==32);
}
static void reset(sl_host *h,uint64_t *now) {
    assert(sl_host_attach(h,device,sizeof device,config,sizeof config,*now,100)==SL_OK);
    uint64_t epoch=h->epoch;
    assert(sl_host_arm_app(h,42,0xa7)==SL_BAD);
    assert(sl_host_queue_app(h,(uint8_t[]){1},1)==SL_BAD);
    assert(sl_host_next_out(h,epoch,*now,10,&(uint64_t){0},&(const uint8_t *){0},&(size_t){0})==SL_WAIT);
    while(h->state==SL_HOST_RESET) {
        sl_hs_op op;
        assert(sl_host_control_next(h,epoch,*now,&op)==SL_OK);
        assert(sl_host_control_done(h,epoch-1,op.token,*now,true,NULL,0)==SL_STALE); ++stale_events;
        uint8_t status[]={h->handshake.state==SL_HS_WAIT_HIGH?0x20:0,0x60};
        assert(sl_host_control_done(h,epoch,op.token,*now,true,op.length?status:NULL,op.length)==SL_OK);
        ++*now;
    }
    assert(h->state==SL_HOST_ID);
}
static void input(sl_host *h,uint64_t now,const uint8_t *p,size_t n) {
    /* Each call below corresponds to one USB packet, including FTDI status. */
    while(n) {
        uint8_t packet[64]={0x20,0x60};
        size_t take=n>62?62:n; memcpy(packet+2,p,take);
        assert(sl_host_in(h,h->epoch,now,packet,take+2)==SL_OK);
        ++ft_packets; p+=take; n-=take;
    }
}
static void probes(sl_host *h,uint64_t *now) {
    const uint8_t id[]={'C','M','P','v',0,0,0,4,'S','C','v','2'};
    const uint8_t version[]={'C','M','P','V',0,0,0,8,0,2,0,18,0,0,0,7};
    const uint8_t *wire; size_t n; uint64_t token;
    assert(sl_host_next_out(h,h->epoch,*now,50,&token,&wire,&n)==SL_OK && n==12 && !memcmp(wire,"CMDv",4));
    ++probe_commands;
    /* An IN callback may precede OUT completion. No buffer reuse before OUT finishes. */
    input(h,*now,id,3); input(h,*now,id+3,sizeof id-3);
    assert(h->state==SL_HOST_VERSION);
    assert(sl_host_next_out(h,h->epoch,*now,50,&(uint64_t){0},&(const uint8_t *){0},&(size_t){0})==SL_WAIT);
    assert(sl_host_out_done(h,h->epoch,token,*now,true,n)==SL_OK);
    ++*now;
    assert(sl_host_next_out(h,h->epoch,*now,50,&token,&wire,&n)==SL_OK && n==12 && !memcmp(wire,"CMDV",4));
    ++probe_commands;
    assert(sl_host_out_done(h,h->epoch,token,*now,true,n)==SL_OK);
    input(h,*now,version,sizeof version);
    assert(h->state==SL_HOST_READ_ONLY && !memcmp(h->version,version+8,8));
    assert(sl_host_queue_app(h,(uint8_t[]){1},1)==SL_BAD);
}
static bool commit(void *ctx,const uint8_t *p,size_t n) {
    unsigned *count=ctx; unsigned seq=*count;
    assert(n==64 && p[0]==(uint8_t)seq && p[1]==(uint8_t)(seq>>8));
    ++*count; return true;
}
static void app_ack(sl_host *h,uint64_t now,const uint8_t *ack,uint8_t datatype) {
    uint8_t packet[12+SL_APP_HEADER]={'P','K','T','U',0,0,0,4+SL_APP_HEADER,datatype,0,0,SL_APP_HEADER};
    memcpy(packet+12,ack,SL_APP_HEADER);
    input(h,now,packet,9); input(h,now,packet+9,sizeof packet-9);
}
static void host(void) {
    sl_host h; sl_host_init(&h); uint64_t now=0;
    reset(&h,&now); probes(&h,&now);
    assert(sl_host_arm_app(&h,42,0xa7)==SL_OK);
    sl_app_receiver game; sl_app_receiver_init(&game,42); unsigned count=0;
    for(unsigned i=0;i<1024;i++) {
        uint8_t body[64]={(uint8_t)i,(uint8_t)(i>>8)};
        const uint8_t *wire; size_t n; uint64_t token;
        assert(sl_host_queue_app(&h,body,sizeof body)==SL_OK);
        assert(sl_host_next_out(&h,h.epoch,now,1200,&token,&wire,&n)==SL_OK);
        assert(n==SL_HOST_OUT_MAX && !memcmp(wire,"CMDU",4));
        assert(wire[4]==0 && wire[5]==0 && wire[6]==0 && wire[7]==0xa7 &&
            wire[8]==0 && wire[9]==0 && wire[10]==0 && wire[11]==SL_APP_WIRE);
        /* Mock cooperating N64 consumes USB_WRITE and emits its application ACK as PKT U. */
        uint8_t ack[SL_APP_HEADER];
        assert(sl_app_receive(&game,wire+12,n-12,commit,&count,ack)==SL_OK);
        if(i%2) {
            assert(sl_host_out_done(&h,h.epoch,token,now,true,n)==SL_OK);
            assert(h.app.status==SL_APP_PENDING); /* USB completion is not delivery. */
            app_ack(&h,now,ack,0xa6); /* Unrelated datatype is not delivery. */
            assert(h.app.status==SL_APP_PENDING);
            app_ack(&h,now,ack,0xa7);
        } else {
            app_ack(&h,now,ack,0xa7);
            assert(sl_host_queue_app(&h,body,sizeof body)==SL_WAIT);
            assert(sl_host_out_done(&h,h.epoch,token,now,true,n)==SL_OK);
        }
        assert(h.app.status==SL_APP_IDLE);
        app_ack(&h,now,ack,0xa7); /* Duplicate ACK harmless. */
        ++app_messages; ++now;
    }
    assert(count==1024);
    const uint8_t *wire; size_t n; uint64_t token;
    uint8_t body[64]={0,4}; assert(sl_host_queue_app(&h,body,sizeof body)==SL_OK);
    assert(sl_host_next_out(&h,h.epoch,now,1200,&token,&wire,&n)==SL_OK);
    assert(sl_host_out_done(&h,h.epoch,token,now,true,n)==SL_OK);
    /* The SC64 G notification lacks a sequence number. Never retry blindly. */
    uint8_t discard[]={0x20,0x60,'P','K','T','G',0,0,0,0};
    assert(sl_host_in(&h,h.epoch,now,discard,sizeof discard)==SL_BAD);
    assert(h.app.status==SL_APP_UNCERTAIN && h.state==SL_HOST_FAULT);
    uint64_t old_epoch=h.epoch,old_token=token;
    reset(&h,&now); probes(&h,&now);
    assert(sl_host_arm_app(&h,42,0xa7)==SL_BAD); /* Last session cannot be reused. */
    assert(sl_host_arm_app(&h,43,0xa7)==SL_OK);
    assert(sl_host_queue_app(&h,body,sizeof body)==SL_OK);
    assert(sl_host_next_out(&h,h.epoch,now,1200,&token,&wire,&n)==SL_OK);
    assert(sl_host_out_done(&h,old_epoch,old_token,now,true,n)==SL_STALE); ++stale_events;
    assert(sl_host_out_done(&h,h.epoch,token,now,true,n-1)==SL_BAD);
    assert(h.app.status==SL_APP_UNCERTAIN);
    reset(&h,&now); probes(&h,&now);
    assert(sl_host_arm_app(&h,44,0xa7)==SL_OK);
    assert(sl_host_queue_app(&h,body,64)==SL_OK);
    assert(sl_host_next_out(&h,h.epoch,now,50,&token,&wire,&n)==SL_OK);
    assert(sl_host_out_done(&h,h.epoch,token,now,true,n)==SL_OK);
    assert(sl_host_tick(&h,h.epoch,now+50)==SL_BAD && h.app.status==SL_APP_UNCERTAIN);
    now+=50;
    reset(&h,&now); probes(&h,&now);
    assert(sl_host_arm_app(&h,45,0xa7)==SL_OK);
    assert(sl_host_queue_app(&h,body,64)==SL_OK);
    assert(sl_host_next_out(&h,h.epoch,now,50,&token,&wire,&n)==SL_OK);
    sl_host_detach(&h);
    assert(h.state==SL_HOST_OFFLINE && h.app.status==SL_APP_UNCERTAIN);
    assert(sl_host_out_done(&h,h.epoch,token,now,true,n)==SL_STALE); ++stale_events;
    /* Bad identity refuses application traffic even when FTDI descriptors matched. */
    reset(&h,&now);
    assert(sl_host_next_out(&h,h.epoch,now,50,&token,&wire,&n)==SL_OK);
    uint8_t wrong[] = {0x20,0x60,'C','M','P','v',0,0,0,4,'N','O','P','E'};
    assert(sl_host_in(&h,h.epoch,now,wrong,sizeof wrong)==SL_BAD);
    assert(h.state==SL_HOST_FAULT && sl_host_arm_app(&h,46,0xa7)==SL_BAD);
    reset(&h,&now);
    assert(sl_host_next_out(&h,h.epoch,now,50,&token,&wire,&n)==SL_OK);
    uint8_t err[] = {0x20,0x60,'E','R','R','v',0,0,0,0};
    assert(sl_host_in(&h,h.epoch,now,err,sizeof err)==SL_BAD);
    assert(h.state==SL_HOST_FAULT);
    reset(&h,&now);
    assert(sl_host_next_out(&h,h.epoch,now,50,&token,&wire,&n)==SL_OK);
    assert(sl_host_in(&h,h.epoch,now,(uint8_t[]){0x20},1)==SL_BAD);
    assert(h.state==SL_HOST_FAULT);
    /* Delayed-input games may announce an initial multi-frame window.
       Frame zero must still be present, and only the configured session/player arms. */
    reset(&h,&now);probes(&h,&now);
    assert(sl_host_prepare_game(&h,46,2,0)==SL_OK);
    uint8_t initial[SL_UDP_MAX];sl_input initial_inputs[3]={{1,2,3},{4,5,6},{7,8,9}};
    size_t initial_len=sl_encode_progress(initial,46,0,0,1,initial_inputs,3);
    uint8_t game_packet[12+SL_UDP_MAX]={'P','K','T','U',0,0,0,(uint8_t)(4+initial_len),2,0,0,(uint8_t)initial_len};
    memcpy(game_packet+12,initial,initial_len);input(&h,now,game_packet,12+initial_len);
    assert(!sl_host_game_ready(&h)); /* Initial session has not consumed any tick. */
    initial_len=sl_encode(initial,46,0,0,initial_inputs,3);
    memcpy(game_packet+12,initial,initial_len);input(&h,now,game_packet,12+initial_len);
    assert(sl_host_game_ready(&h) && sl_host_arm_game(&h,46,2,0)==SL_OK);
    uint8_t forwarded[SL_UDP_MAX];size_t forwarded_len;
    assert(sl_host_take_input(&h,forwarded,&forwarded_len)==SL_OK &&
           forwarded_len==initial_len && !memcmp(forwarded,initial,initial_len));
    assert(sl_host_enable_semantic(&h)==SL_OK);
    /* Final raw window and phase can arrive before the same owner pump. */
    initial_len=sl_encode_progress(initial,46,0,97,99,initial_inputs,3);
    game_packet[7]=(uint8_t)(4+initial_len);game_packet[11]=(uint8_t)initial_len;
    memcpy(game_packet+12,initial,initial_len);input(&h,now,game_packet,12+initial_len);
    assert(h.input_pending);
    sl_phase phase={46,100,0};uint8_t event[SL_ACTION_SIZE];
    assert(sl_phase_encode(event,&phase)==SL_PHASE_SIZE);
    uint8_t semantic[12+SL_ACTION_SIZE]={'P','K','T','U',0,0,0,4+SL_ACTION_SIZE,2,0,0,SL_ACTION_SIZE};
    memcpy(semantic+12,event,SL_ACTION_SIZE);
    input(&h,now,semantic,sizeof semantic);
    assert(h.semantic_started&&sl_host_take_input(&h,forwarded,&forwarded_len)==SL_OK&&
           forwarded_len==initial_len&&!memcmp(forwarded,initial,initial_len));
    assert(sl_host_take_input(&h,forwarded,&forwarded_len)==SL_WAIT);
    assert(sl_host_take_semantic(&h,forwarded,&forwarded_len)==SL_OK&&
           forwarded_len==SL_PHASE_SIZE&&!memcmp(forwarded,event,SL_PHASE_SIZE));
    sl_action action={46,123,1,0,3,SL_ACTION_MOVE,2};
    assert(sl_action_encode(event,&action)==SL_ACTION_SIZE);
    memcpy(semantic+12,event,SL_ACTION_SIZE);input(&h,now,semantic,sizeof semantic);
    assert(sl_host_take_semantic(&h,forwarded,&forwarded_len)==SL_OK&&!memcmp(forwarded,event,SL_ACTION_SIZE));
    assert(sl_host_take_semantic(&h,forwarded,&forwarded_len)==SL_WAIT);
    sl_terminal terminal={46,999,100,SL_TERMINAL_OUTCOME,0,2};
    assert(sl_terminal_encode(event,&terminal)==SL_TERMINAL_SIZE);
    memcpy(semantic+12,event,SL_TERMINAL_SIZE);input(&h,now,semantic,sizeof semantic);
    terminal.type=SL_TERMINAL_END;assert(sl_terminal_encode(event,&terminal)==SL_TERMINAL_SIZE);
    memcpy(semantic+12,event,SL_TERMINAL_SIZE);input(&h,now,semantic,sizeof semantic);
    assert(sl_host_take_semantic(&h,forwarded,&forwarded_len)==SL_OK&&forwarded[4]==SL_TERMINAL_OUTCOME);
    assert(sl_host_take_semantic(&h,forwarded,&forwarded_len)==SL_OK&&forwarded[4]==SL_TERMINAL_END);
    assert(sl_host_take_semantic(&h,forwarded,&forwarded_len)==SL_WAIT);
    /* An old raw SI window cannot silently reenter the semantic session. */
    uint8_t packet[64]={0x20,0x60};
    memcpy(packet+2,game_packet,12+initial_len);
    assert(sl_host_in(&h,h.epoch,now,packet,14+initial_len)==SL_BAD&&h.state==SL_HOST_FAULT);
    puts("Semantic phase/action mailbox and forbidden raw-window fallback passed");
    printf("Successful read-only probe commands: %u; application messages: %u; mock FTDI packets: %u; stale host callbacks: %u\n",probe_commands,app_messages,ft_packets,stale_events);
    puts("Discard, short OUT, timeout and disconnect blocked without replay");
}
#ifdef SL_PARTY_HOST
static void party_packet(sl_host *h,uint64_t now,const uint8_t wire[SL_PARTY_CART_WIRE]){
    uint8_t packet[12+SL_PARTY_CART_WIRE]={'P','K','T','U',0,0,0,4+SL_PARTY_CART_WIRE,2,0,0,SL_PARTY_CART_WIRE};
    memcpy(packet+12,wire,SL_PARTY_CART_WIRE);input(h,now,packet,sizeof packet);
}
static void party_host(void){
    sl_host h;sl_host_init(&h);uint64_t now=0;
    reset(&h,&now);probes(&h,&now);
    assert(sl_host_prepare_party(&h,100,2,3,15)==SL_OK);
    assert(sl_host_arm_party(&h,100,2,3,15)==SL_BAD);
    uint8_t raw[SL_PARTY_CART_WIRE],out[SL_PARTY_CART_WIRE],first[4]={1,2,3,4};
    assert(sl_party_cart_encode(raw,99,3,15,SL_PARTY_OFFER,1,first,4));
    party_packet(&h,now,raw);assert(!sl_host_game_ready(&h));
    assert(sl_party_cart_encode(raw,100,2,15,SL_PARTY_OFFER,1,first,4));
    party_packet(&h,now,raw);assert(!sl_host_game_ready(&h));
    assert(sl_party_cart_encode(raw,100,3,15,SL_PARTY_OFFER,1,first,4));
    party_packet(&h,now,raw);party_packet(&h,now,raw);assert(sl_host_game_ready(&h));
    assert(sl_host_arm_party(&h,100,2,3,15)==SL_OK);
    assert(sl_host_take_party(&h,out)==SL_OK&&!memcmp(raw,out,sizeof raw));
    assert(sl_host_take_party(&h,out)==SL_WAIT);
    assert(sl_host_queue_app(&h,first,4)==SL_BAD);
    uint8_t vector[16]={0};memcpy(vector+12,first,4);
    assert(sl_party_cart_encode(raw,100,3,15,SL_PARTY_BUNDLE,1,vector,16));
    assert(sl_host_queue_party(&h,raw)==SL_OK);
    const uint8_t *wire;size_t n;uint64_t token;
    assert(sl_host_next_out(&h,h.epoch,now,50,&token,&wire,&n)==SL_OK&&n==60&&!memcmp(wire,"CMDU",4)&&!memcmp(wire+12,raw,sizeof raw));
    assert(sl_host_out_done(&h,h.epoch,token,now,true,n)==SL_OK&&h.awaiting_response);
    assert(sl_host_next_out(&h,h.epoch,now,50,&token,&wire,&n)==SL_WAIT);
    sl_party_game game;assert(sl_party_game_init(&game,15)&&sl_party_game_step(&game,1,vector));
    uint8_t snap[28];sl_party_game_snapshot(&game,snap);
    assert(sl_party_cart_encode(raw,100,3,15,SL_PARTY_RECEIPT,1,snap,28));
    party_packet(&h,now,raw);party_packet(&h,now,raw);assert(!h.awaiting_response);
    assert(sl_host_take_party(&h,out)==SL_OK&&!memcmp(raw,out,sizeof raw));
    assert(sl_host_take_party(&h,out)==SL_WAIT);
    /* Exactly one outstanding USB write; no blind retry on receipt timeout. */
    assert(sl_party_cart_encode(raw,100,3,15,SL_PARTY_BUNDLE,2,vector,16));
    assert(sl_host_queue_party(&h,raw)==SL_OK);
    assert(sl_host_next_out(&h,h.epoch,now,50,&token,&wire,&n)==SL_OK);
    assert(sl_host_out_done(&h,h.epoch,token,now,true,n)==SL_OK);
    assert(sl_party_cart_encode(raw,100,3,15,SL_PARTY_RECEIPT,1,snap,28));
    party_packet(&h,now,raw);assert(h.awaiting_response);
    assert(sl_host_tick(&h,h.epoch,now+50)==SL_BAD&&h.state==SL_HOST_FAULT);
    puts("PARTY FTDI mailbox, role/session validation, exact native receipt and timeout/no retry passed");
}
#endif
int main(void) { descriptors(); printf("Malformed/truncated descriptor cases rejected: %u\n",rejected); host();
#ifdef SL_PARTY_HOST
 party_host();
#endif
 puts("PASS"); return 0; }
