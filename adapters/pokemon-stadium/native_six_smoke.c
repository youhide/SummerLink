#define _POSIX_C_SOURCE 200809L
#define M64P_CORE_PROTOTYPES
#include "m64p_frontend.h"
#include "m64p_common.h"
#include "m64p_config.h"
#include "m64p_debugger.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <dlfcn.h>
#include "emulator_link.h"
#include "stadium_clock.h"
static unsigned count,network_enabled,network_failed,outage_at,outage_seen,delay_ops;
static sl_emulator_link link;
static sl_stadium_clock clock_service,animation_service;
static uint64_t animation_digest=UINT64_C(14695981039346656037);
static unsigned clock_active,clock_errors,native_checks,native_seeded;
static const uint32_t native_entry[3]={0x8000b444,0x8000d984,0x8001b164};
static const uint32_t native_state[3]={0x80050cd4,0x80050dd4,0x800510f4};
static uint32_t jal(uint32_t p){return 0x0c000000u|((p>>2)&0x03ffffff);}
static void native_seed(uint32_t overlay){
    /* Original clock code and redirected calls already reside in the ROM.
       The native boot code already seeded all domains; only observe them. */
    static const uint32_t calls[]={0x6f740,0x6f7f0,0x76940};
    for(unsigned i=0;i<3;i++){
      uint32_t pc=overlay+calls[i];
      if(DebugMemRead32(pc)!=jal(native_entry[i])){
        fprintf(stderr,"Unexpected resident clock call after relocation %08x\n",pc);abort();}
      if(DebugMemRead32(native_state[i])!=clock_service.state[i]||DebugMemRead32(native_state[i]+4)){
        fprintf(stderr,"Native boot seed mismatch %08x\n",native_state[i]);abort();}
    }
    if(DebugMemRead32(overlay+0xc390)!=jal(0x80050154)||
       DebugMemRead32(overlay+0x7685c)!=jal(native_entry[2])||
       DebugMemRead32(0x8005e424)!=animation_service.state[0]||
       DebugMemRead32(0x8005e428)!=0)abort();
    if(DebugMemRead32(overlay+0xf930)!=jal(0x803f0028)||DebugMemRead32(overlay+0xf98c)!=jal(0x803f0030)||DebugMemRead32(overlay+0xf9b8)!=jal(0x803f0020))abort();
    native_seeded=1;
}
static void native_compare(void){
    if(!native_seeded)return;
    for(unsigned i=0;i<3;i++){
        if(DebugMemRead32(native_state[i])!=clock_service.state[i]||
           DebugMemRead32(native_state[i]+4)!=clock_service.draws[i]){clock_errors++;abort();}
    }
    if(DebugMemRead32(0x8005e424)!=animation_service.state[0]||DebugMemRead32(0x8005e428)!=animation_service.draws[0])abort();
    native_checks++;
}
static uint64_t deterministic_digest=UINT64_C(14695981039346656037);
static unsigned mode,role,staged,consumed,substitute_errors,raw_pointer_errors,trap_hit;
static unsigned scene,scene_start,pending_loader,team_base,handler,handler_start;
static const unsigned rental_offsets[]={0x2208,0x2284,0x23e4,0x2b1c,0x4e2c,0x7060,0xaa28,0xa2a8,0x7bf4,0x71b0,0x2ed8,0xc388,0xd77c,0xf89c};
static unsigned rental_hits[14];
static unsigned battle_base,battle_hits[17],winner_seen,battle_returned,ko_seen;
static const unsigned battle_offsets[]={0x0e88,0x0fbc,0x28734,0x20108,0x726d0,0x6f740,0x6f748,0x6f7f0,0x6f7f8,0x76940,0x76948,0xe1cc,0xf27c,0xc398,0x76864,0xe490,0xeb1c};
static uint64_t rng_digest=UINT64_C(14695981039346656037),state_digest=UINT64_C(14695981039346656037);
static uint32_t want[2];
#include "session.h"
#include "stadium_terminal.h"
#include "stadium_phase.h"
static uint64_t outcome_digest(unsigned winner);
#include <string.h>
#include <time.h>
static struct {
    sl_app_sender sender;
    uint32_t arg[2],rsp[2],sequence,release_after;
    uint8_t rx[128],tx[128],queued[SL_UDP_MAX];
    size_t pending,received,queued_len;
    unsigned reads,writes,windows,acks,keys,outcomes,ends;
} mock;
static uint32_t network_pair[2];
static sl_action action_pair[2];
static unsigned semantic_events,actual_commits,semantic_local_polls,menu_polls;
static uint64_t action_digest=UINT64_C(14695981039346656037);
static uint32_t raw_local;
static uint64_t host_ms(void){
    struct timespec t;
    if(clock_gettime(CLOCK_MONOTONIC,&t))abort();
    return (uint64_t)t.tv_sec*1000+(uint64_t)t.tv_nsec/1000000;
}
static void native_out(size_t n){
    if(n==SL_PHASE_SIZE&&!memcmp(mock.tx,SL_PHASE_MAGIC,4)){
        sl_phase phase;
        if(!sl_phase_decode(mock.tx,n,&phase)||phase.session!=link.lockstep.session||phase.role!=role||
           phase.frontier!=link.exchanged||!sl_emulator_link_bridge_phase(&link,mock.tx,n))abort();
        return;
    }
    if(n==SL_ACTION_SIZE&&!memcmp(mock.tx,SL_ACTION_MAGIC,4)){
        sl_action local,remote;
        if(!sl_action_decode(mock.tx,n,&local)||local.session!=link.lockstep.session||local.role!=role||
           mock.queued_len||!sl_emulator_link_bridge_local(&link,mock.tx,n,mock.queued,&mock.queued_len)||!sl_action_decode(mock.queued,mock.queued_len,&remote))abort();
        action_pair[role]=local;action_pair[1-role]=remote;
        semantic_events++;
        for(unsigned i=0;i<2;i++){
            action_digest=(action_digest^action_pair[i].digest)*UINT64_C(1099511628211);
            action_digest=(action_digest^((uint32_t)action_pair[i].kind<<8|action_pair[i].slot))*UINT64_C(1099511628211);
        }
        mock.queued_len=sl_action_encode(mock.queued,&remote);
        printf("Semantic decision %u mask %u choices %u:%u / %u:%u digest %016llx in poll %u\n",local.decision,local.mask,
           action_pair[0].kind,action_pair[0].slot,action_pair[1].kind,action_pair[1].slot,(unsigned long long)local.digest,staged);fflush(stdout);
        return;
    }
    if(n==SL_TERMINAL_SIZE&&!memcmp(mock.tx,SL_TERMINAL_MAGIC,4)){
        sl_terminal event;
        if(!sl_terminal_decode(mock.tx,n,&event)||event.session!=link.lockstep.session||event.role!=role)abort();
        if(event.type==SL_TERMINAL_OUTCOME){
            uint64_t actual=outcome_digest(event.winner);
            if(actual!=event.digest||event.frame>link.exchanged||
               !sl_emulator_link_mark_outcome(&link,event.winner,event.digest))abort();
            if(mock.queued_len||!sl_emulator_link_bridge_local(&link,mock.tx,n,mock.queued,&mock.queued_len)||mock.queued_len)abort();
            mock.outcomes++;
            printf("Native SC64 outcome event %016llx winner %u at poll %u\n",(unsigned long long)event.digest,event.winner,event.frame);fflush(stdout);
        }else{
            if(!link.outcome_ready||event.digest!=link.outcome||event.winner!=link.winner||
               event.frame!=link.exchanged||mock.queued_len||!sl_emulator_link_bridge_local(&link,mock.tx,n,mock.queued,&mock.queued_len)||!mock.queued_len)abort();
            mock.ends++;
            printf("Native SC64 end event %016llx polls %u/%u terminal fill %u sent/dropped %u/%u\n",
                (unsigned long long)event.digest,link.end_frame,link.remote_end_frame,link.terminal_fill,link.terminal_sent,link.terminal_dropped);fflush(stdout);
        }
        return;
    }
    if(n==SL_APP_HEADER&&!memcmp(mock.tx,"SLA1",4)){
        sl_result r=sl_app_ack(&mock.sender,mock.tx,n);
        if(r!=SL_OK&&r!=SL_STALE){fprintf(stderr,"Mock app ack %d\n",r);abort();}
        mock.acks++;return;
    }
    sl_input_packet decoded;
    if(sl_decode_inputs(link.lockstep.session,role,mock.tx,n,&decoded)!=SL_OK){fprintf(stderr,"Invalid native window\n");abort();}
    mock.windows++;
    uint32_t frame=link.lockstep.next;
    if(outage_at&&frame>=outage_at)return;
    if(frame<decoded.first){fprintf(stderr,"Native window skipped frame\n");abort();}
    if(frame-decoded.first>=decoded.count)return; /* repeated retained window */
    sl_input local=decoded.input[frame-decoded.first];
    uint32_t packed=(uint32_t)local.buttons<<16|(uint32_t)(uint8_t)local.x<<8|(uint8_t)local.y;
    if(!sl_emulator_link_exchange(&link,packed,network_pair)){
        fprintf(stderr,"Native mock network failed at frame %u\n",frame);abort();}
    sl_input other={(uint16_t)(network_pair[1-role]>>16),(int8_t)(network_pair[1-role]>>8),(int8_t)network_pair[1-role]};
    if(mock.queued_len){fprintf(stderr,"Unsent mock remote window\n");abort();}
    mock.release_after=mock.sequence;
    if(delay_ops&&frame%31==7)mock.release_after+=delay_ops;
    mock.queued_len=sl_encode_progress(mock.queued,link.lockstep.session,1-role,frame,frame+1,&other,1);
    if(!mock.queued_len)abort();
}
static bool sc64_read(uint32_t addr,uint32_t *value){
    mock.reads++;*value=0;
    if(addr==0x1fff000c){*value=0x53437632;return true;}
    if(addr==0x1fff0000)return true;
    if(addr==0x1fff0004||addr==0x1fff0008){*value=mock.rsp[(addr-0x1fff0004)/4];return true;}
    if(addr<0x1ffe0000||addr>=0x1ffe0080||(addr&3))return false;
    size_t i=addr-0x1ffe0000;
    for(unsigned j=0;j<4&&i+j<mock.received;j++)*value|=(uint32_t)mock.rx[i+j]<<(24-8*j);
    return true;
}
static bool sc64_write(uint32_t addr,uint32_t value){
    mock.writes++;
    if(addr==0x1fff0010){
        static const uint32_t key[]={0,0x5f554e4c,0x4f434b5f};
        return mock.keys<3&&value==key[mock.keys++];
    }
    if(addr==0x1fff0004||addr==0x1fff0008){mock.arg[(addr-0x1fff0004)/4]=value;return true;}
    if(addr==0x1fff0000){
        mock.rsp[0]=mock.rsp[1]=0;
        switch(value){
          case 'u':{
            if(mock.sender.status==SL_APP_IDLE&&mock.queued_len&&mock.sequence>=mock.release_after){
                if(sl_app_begin(&mock.sender,mock.queued,mock.queued_len)!=SL_OK)return false;
                mock.queued_len=0;
            }
            if(!mock.pending){
                const uint8_t *p;size_t n;
                sl_result r=sl_app_send_due(&mock.sender,host_ms(),1000,&p,&n);
                if(r==SL_OK){memcpy(mock.rx,p,n);mock.pending=n;}
                else if(r!=SL_WAIT)return false;
            }
            if(mock.pending){mock.rsp[0]=2;mock.rsp[1]=(uint32_t)mock.pending;}
            return true;
          }
          case 'm':
            if(mock.arg[0]!=0x1ffe0000||mock.arg[1]!=mock.pending||!mock.pending)return false;
            mock.received=mock.pending;mock.pending=0;return true;
          case 'U':return true;
          case 'M':{
            size_t n=mock.arg[1]&0xffffff;
            if(mock.arg[0]!=0x1ffe0080||mock.arg[1]>>24!=2||!n||n>128)return false;
            native_out(n);return true;
          }
          default:return false;
        }
    }
    if(addr<0x1ffe0080||addr>=0x1ffe0100||(addr&3))return false;
    size_t i=addr-0x1ffe0080;
    for(unsigned j=0;j<4;j++)mock.tx[i+j]=(uint8_t)(value>>(24-8*j));
    return true;
}
static uint64_t outcome_digest(unsigned winner);
static void mock_signal(void){
    const uint32_t m=0x803fe000;
    uint32_t seq=DebugMemRead32(m),op=DebugMemRead32(m+4),addr=DebugMemRead32(m+8),value=DebugMemRead32(m+12);
    if(seq!=mock.sequence+1||DebugMemRead32(m+16)!=mock.sequence)abort();
    bool ok=op==1?sc64_read(addr,&value):op==2?sc64_write(addr,value):false;
    if(!ok){fprintf(stderr,"Mock SC64 op %u addr %08x value %08x failed\n",op,addr,value);abort();}
    DebugMemWrite32(m+12,value);DebugMemWrite32(m+20,1);DebugMemWrite32(m+16,seq);mock.sequence=seq;
}
static unsigned hp_seen[2],hp_initial[2],hp_last[2],hp_changes,active_inputs[2],roster_seen[2],roster_index[2],replacements[2],ko_mask[2];
static int ram_range(uint32_t p,unsigned length){return p>=0x80000000 && p<=0x80800000-length;}
static uint32_t active_state(unsigned side){
 if(!battle_base||side>1)return 0;
 for(unsigned i=0;i<2;i++){
    uint32_t p=DebugMemRead32(battle_base+0x900a0+4*i);
    if(!ram_range(p,0xa0c) || (p&3))continue;
    uint32_t team=DebugMemRead32(p+0x724);
    if(ram_range(team,0x21c) && DebugMemRead8(team+1)==side)return p+0x654;
 }
 return 0;
}
static uint64_t outcome_digest(unsigned winner){
    uint64_t digest=(UINT64_C(14695981039346656037)^winner)*UINT64_C(1099511628211);
    unsigned seen=0;
    for(unsigned role_index=0;role_index<2;role_index++){
        for(unsigned slot=0;slot<4;slot++){
            uint32_t team=0x800ae674+0x21c*slot;
            unsigned num=DebugMemRead8(team+2);
            if(DebugMemRead8(team+1)!=role_index||!DebugMemRead8(team)||!num||num>6)continue;
            seen|=1u<<role_index;
            digest=(digest^num)*UINT64_C(1099511628211);
            for(unsigned i=0;i<num;i++){
                uint32_t mon=team+0x1c+0x54*i;
                const unsigned fields[]={0,2,3,5,0x20,0x21,0x22,0x23};
                for(unsigned j=0;j<sizeof fields/sizeof fields[0];j++)
                    digest=(digest^DebugMemRead8(mon+fields[j]))*UINT64_C(1099511628211);
            }
            break;
        }
    }
    if(seen!=3)abort();
    for(unsigned i=0;i<3;i++){
        digest=(digest^clock_service.state[i])*UINT64_C(1099511628211);
        digest=(digest^clock_service.draws[i])*UINT64_C(1099511628211);
    }
    return digest;
}
static uint32_t battle_button(unsigned side,unsigned n){
 static const uint32_t move_button[]={0x00080000,0x00010000,0x00040000,0x00020000};
 static const uint32_t party_button[]={0x00080000,0x00020000,0x40000000,0x00010000,0x00040000,0x80000000};
 uint32_t state=active_state(side); if(!state || n%20>=3)return 0;
 unsigned option=DebugMemRead32(state+0x10);
 if(option==0)return 0x80000000;
 if(option==1){
   unsigned best=0,score=side?UINT32_MAX:0;
   for(unsigned i=0;i<4;i++){
      unsigned move=DebugMemRead8(state+0x38+0x1f+i),pp=DebugMemRead8(state+0x38+0x32+i);
      if(!move || move>165 || !pp)continue;
      unsigned power=DebugMemRead8(0x80072c40+(move-1)*6+2);
      unsigned accuracy=DebugMemRead8(0x80072c40+(move-1)*6+4);
      if(side&&!power)continue;
      unsigned points=power*(accuracy+1)+1;
      if((!side&&points>score)||(side&&points<score)){score=points;best=i;}
   }
   return move_button[best];
 }
 if(option==2){
   uint32_t team=DebugMemRead32(state-0x654+0x724);
   if(!ram_range(team,0x21c))return 0;
   unsigned roster_count=DebugMemRead8(team+2),current=DebugMemRead32(state+8);
   if(roster_count>6)return 0;
   for(unsigned i=0;i<roster_count;i++)if(i!=current&&DebugMemRead16(team+0x1c+0x54*i+2))return party_button[i];
 }
 return 0;
}
static uint64_t override_digest=UINT64_C(14695981039346656037);
static uint32_t readpad(unsigned p) {
 uint32_t r=0;for(unsigned i=0;i<4;i++)r=(r<<8)|DebugMemRead8(p+i);return r;
}

static void (*set_frame)(unsigned);
static void (*set_local_pad)(uint32_t);
static uint64_t input_digest=UINT64_C(14695981039346656037);
static unsigned input_ptr,input_samples,pa1_errors,pa2_errors,return_mismatch;
static const unsigned addresses[]={0x80005ab0,0x80005ae4,0x80058fd4,0x800290d4,0x8002eec8,0x8002a08c,0x80001370,0x80005aec,0x80058da0,0x80005d48,0x8005b950,0x800293ec,0x80029848,0x80029944,0x80029be0,0x8002ae08,0x8002a690,0x84002ae8,0x80029f98,0x80029fd4,0x8002a010,0x8002a128,0x8002a198,0x8002a1d8,0x8002b720,0x8002b860,0x8002b8a8,0x80029040,0x8002a018,0x8002a1e8};
static unsigned hits[30], ram_call_matches, pad_zero, pad_trampoline;
static void dbg_init(void){
 if(DebugBreakpointCommand(M64P_BKP_CMD_ADD_ADDR,0x803fe800,NULL)<0||DebugBreakpointCommand(M64P_BKP_CMD_ADD_ADDR,0x80005a98,NULL)<0||DebugBreakpointCommand(M64P_BKP_CMD_ADD_ADDR,0x803f2f18,NULL)<0)abort();
 for(unsigned i=0;i<30;i++)if(DebugBreakpointCommand(M64P_BKP_CMD_ADD_ADDR,addresses[i],NULL)<0)abort();
 if(DebugSetRunState(M64P_DBG_RUNSTATE_RUNNING)!=M64ERR_SUCCESS)abort();
}
static void dbg_update(unsigned pc){
 if(pc==0x803fe800)mock_signal();
 if(pc==0x803f2f18){
   unsigned status=DebugMemRead32(0x803ff010);
   if(outage_at&&status==3&&link.exchanged==outage_at&&consumed==outage_at&&staged==outage_at+1){
      outage_seen=1;
      printf("Native outage stopped after %u confirmed polls; next poll withheld; actual runtime status %u\n",consumed,status);
      CoreDoCommand(M64CMD_STOP,0,NULL);
      DebugSetRunState(M64P_DBG_RUNSTATE_RUNNING);
      return;
   }
   fprintf(stderr,"Native poll trapped at %u status %u mock seq %u R%u W%u keys %u windows %u ACKs %u exchanges %u\n",staged,status,mock.sequence,mock.reads,mock.writes,mock.keys,mock.windows,mock.acks,link.exchanged);abort();
 }
 for(unsigned i=0;i<30;i++)if(pc==addresses[i]){hits[i]++;if((i>=11&&i<=23)||i==5){scene=i;scene_start=staged;if(i>=18&&i<=23)pending_loader=i;printf("Scene %u at frame %u sample %u\n",scene,count,staged);fflush(stdout);}else if(i>=24&&i<=26){if(hits[i]<=8){int64_t *r=DebugGetCPUDataPtr(M64P_CPU_REG_REG);printf("Setup call %u arg0 %u at sample %u\n",i,i==24?(unsigned)r[4]:0,staged);fflush(stdout);}}}
 if(pc==addresses[27] && pending_loader){
   int64_t *regs=DebugGetCPUDataPtr(M64P_CPU_REG_REG);
   printf("Relocated loader scene %u entry %08x at sample %u\n",pending_loader,(uint32_t)regs[2],staged);
   fflush(stdout);
   if(pending_loader==20){
     team_base=(uint32_t)regs[2];
     for(unsigned i=0;i<14;i++)if(DebugBreakpointCommand(M64P_BKP_CMD_ADD_ADDR,team_base+rental_offsets[i],NULL)<0)abort();
   }
   if(pending_loader==23){
     battle_base=(uint32_t)regs[2];
     if(sl_stadium_clock_init(&clock_service,network_enabled?link.lockstep.session:123,1)!=SL_OK||
        sl_stadium_clock_begin(&clock_service,0)!=SL_OK||
        sl_stadium_clock_init(&animation_service,link.lockstep.session,2)!=SL_OK||
        sl_stadium_clock_begin(&animation_service,0)!=SL_OK)abort();
     clock_active=1;
     native_seed(battle_base);
     for(unsigned i=0;i<17;i++)if(DebugBreakpointCommand(M64P_BKP_CMD_ADD_ADDR,battle_base+battle_offsets[i],NULL)<0)abort();
   }
   pending_loader=0;
 }
 if(pc==addresses[29] && battle_base){
   native_compare();
   if(DebugMemRead32(0x803ff030)!=1||!link.outcome_ready||mock.ends!=1||mock.outcomes!=1){
      fprintf(stderr,"Native end rendezvous failed at %u\n",staged);abort();}
   printf("Native terminal result %016llx, end polls %u/%u, terminal fill %u, sent/dropped %u/%u\n",
      (unsigned long long)link.outcome,link.end_frame,link.remote_end_frame,link.terminal_fill,link.terminal_sent,link.terminal_dropped);fflush(stdout);
   battle_returned=1;printf("Battle engine returned at sample %u\n",staged);fflush(stdout);
   for(unsigned i=0;i<17;i++)DebugBreakpointCommand(M64P_BKP_CMD_REMOVE_ADDR,battle_base+battle_offsets[i],NULL);
   battle_base=0;
   CoreDoCommand(M64CMD_STOP,0,NULL);
 }
 if(battle_base){
   for(unsigned i=0;i<17;i++)if(pc==battle_base+battle_offsets[i]){
     battle_hits[i]++;
     if(i==15||i==16){
       int64_t *r=DebugGetCPUDataPtr(M64P_CPU_REG_REG);
       uint32_t p=(uint32_t)r[4],team=DebugMemRead32(p+0x724),state=p+0x654;
       if(!ram_range(p,0xa0c)||!ram_range(team,0x21c))abort();
       unsigned side=DebugMemRead8(team+1);
       if(side>1||!semantic_events)abort();
       sl_action a=action_pair[side];
       if(a.kind!=SL_ACTION_PASS){
          unsigned slot=DebugMemRead32(state+(i==15?0x18:0x14));
          unsigned command=DebugMemRead32(state+4);
          if(slot!=a.slot||(i==15?(a.kind!=SL_ACTION_SWITCH||command!=2):(a.kind==SL_ACTION_SWITCH||command!=1)))abort();
       }
       actual_commits++;
     }
     if(i==6||i==8||i==10||i==13||i==14){
       int64_t *regs=DebugGetCPUDataPtr(M64P_CPU_REG_REG);
       if(i!=13)rng_digest=(rng_digest^(uint32_t)regs[2])*UINT64_C(1099511628211);
       uint32_t replacement;
       if(!clock_active||sl_stadium_clock_read(i==13?&animation_service:&clock_service,(sl_stadium_domain)(i==6||i==13?0:i==8?1:2),&replacement)!=SL_OK){clock_errors++;CoreDoCommand(M64CMD_STOP,0,NULL);}
       else {if((uint32_t)regs[2]!=replacement){fprintf(stderr,"Native Count divergence %08x != %08x\n",(uint32_t)regs[2],replacement);clock_errors++;abort();}native_compare();if(i==13)animation_digest=(animation_digest^replacement)*UINT64_C(1099511628211);else deterministic_digest=(deterministic_digest^replacement)*UINT64_C(1099511628211);}
     }
     if(i==0){
       uint32_t p=DebugMemRead32(battle_base+0x902d0);
       if(p>=0x80000000 && p<0x807fff00){
         unsigned winner=DebugMemRead32(p+0x40),phase=DebugMemRead32(p+0x38);
         state_digest=(state_digest^phase)*UINT64_C(1099511628211);
         state_digest=(state_digest^winner)*UINT64_C(1099511628211);
         for(unsigned side=0;side<2;side++){
           uint32_t state=active_state(side);
           if(state){
             unsigned index=DebugMemRead32(state+8);
             if(index>=6)continue;
             unsigned hp=DebugMemRead16(state+0x38+0x0c),maxhp=DebugMemRead16(state+0x38+0x28);
             if(maxhp && hp<=maxhp){
               if(hp&&(!roster_seen[side]||roster_index[side]!=index)){
                 if(roster_seen[side]){replacements[side]++;printf("Replacement side %u index %u sample %u\n",side,index,staged);fflush(stdout);}
                 roster_seen[side]=1;roster_index[side]=index;hp_last[side]=hp;
             }
             if(!hp_seen[side]&&hp){hp_seen[side]=1;hp_initial[side]=hp;hp_last[side]=hp;printf("Initial display HP role %u HP %u max %u sample %u\n",side,hp,maxhp,staged);fflush(stdout);}
               if(hp_seen[side]&&hp!=hp_last[side]){hp_changes++;hp_last[side]=hp;if(hp==0&&!(ko_mask[side]&(1u<<index))){ko_mask[side]|=1u<<index;ko_seen++;}printf("Battle HP change side %u HP %u at sample %u\n",side,hp,staged);fflush(stdout);}
               state_digest=(state_digest^hp)*UINT64_C(1099511628211);
               state_digest=(state_digest^DebugMemRead8(state+0x38+0x15))*UINT64_C(1099511628211);
             }
           }
         }
         if(winner&&!winner_seen){winner_seen=winner;printf("Winner observed %u at sample %u\n",winner,staged);fflush(stdout);}
       }
     }
     if(i==3||i==4||i==11){if(battle_hits[i]<=8){printf("Battle event %u at sample %u\n",i,staged);fflush(stdout);}}
   }
 }
 if(pc==addresses[28] && team_base){
   for(unsigned i=0;i<14;i++)DebugBreakpointCommand(M64P_BKP_CMD_REMOVE_ADDR,team_base+rental_offsets[i],NULL);
   team_base=0;
 }
 if(team_base && scene==20){
   for(unsigned i=0;i<14;i++)if(pc==team_base+rental_offsets[i]){
     if(rental_hits[i]++==0 || i==8 || i==10){printf("Rental handler %u at sample %u\n",i,staged);fflush(stdout);}
     if(i==4 || i==5 || i==6 || i==11 || i==12 || i==13){
       if(handler!=i+1){handler=i+1;handler_start=staged;printf("Active handler %u at sample %u\n",handler,staged);fflush(stdout);}
     }
     if(i==4 && rental_hits[i]%60==1){printf("Slot cursor %u at sample %u\n",DebugMemRead16(team_base+0x3e568),staged);fflush(stdout);}
   }
 }
 if(pc==addresses[2]){
   int64_t *reg=DebugGetCPUDataPtr(M64P_CPU_REG_REG);
   input_ptr=(uint32_t)reg[4];if(input_ptr!=0x800a7510)raw_pointer_errors++;
 }
 if(pc==addresses[2] || pc==addresses[6]){
   int64_t *reg=DebugGetCPUDataPtr(M64P_CPU_REG_REG);
   if((uint32_t)reg[31]!=0x80005aec)return_mismatch++;
 }
 if(pc==addresses[7] && input_ptr>=0x80000000 && input_ptr<=0x803fffe8){
   for(unsigned i=0;i<4;i++){
     for(unsigned b=0;b<5;b++){input_digest^=DebugMemRead8(input_ptr+6*i+b);input_digest*=UINT64_C(1099511628211);}
   }
   pa1_errors+=DebugMemRead8(input_ptr+4)!=0;
   pa2_errors+=DebugMemRead8(input_ptr+10)!=0;
   raw_local=readpad(0x800a7510);
   input_samples++;
 }
 if(pc==0x80005a98){
   unsigned n=staged+1;
   want[0]=(n>=140 && n%90<4?0x10000000:0)|(n>=140 && n%90>=45 && n%90<49?0x80000000:0);
   if(scene==12){
     unsigned elapsed=n-scene_start;
     want[0]=elapsed>=90&&elapsed<94?0x04000000:
        elapsed>=160&&elapsed<164?0x01000000:
        elapsed>=230&&elapsed<234?0x80000000:0;
   }
   if(scene==18 || scene==19 || scene==21){
      unsigned elapsed=n-scene_start;
      want[0]=elapsed>=80 && elapsed%60<4?0x80000000:0;
    }
    if(scene==22){
     static const uint32_t buttons[]={0x40000000,0x00020000,0x00080000,0x80000000,0x00040000,0x00010000,0x80000000};
     unsigned t=n-scene_start;
     want[0]=0;
     if(t>=100 && (t-100)/40<7 && (t-100)%40<3)want[0]=buttons[(t-100)/40];
   }
   if(scene==20){
      unsigned elapsed=n-scene_start;
      want[0]=0;
      if(handler==0 || handler==5){if(elapsed>=80 && elapsed%60<3)want[0]=0x80000000;}
      else {
        unsigned t=n-handler_start;
        if(handler==7){
          if(t>=8&&t%70>=8&&t%70<11)want[0]=0x04000000;
          else if(t>=35&&t%70>=35&&t%70<38)want[0]=0x80000000;
        } else if(handler==12||handler==13){
          if(t>=12&&t%40>=12&&t%40<15)want[0]=0x80000000;
        }
      }
    }
    want[1]=(n>=300 && n%120<4?0x80000000:0)|((n&1)?0x05fb:0xfb05);
   if(scene>=18&&scene<=23)want[1]=want[0];
   if(scene==23){
      want[0]=battle_button(0,n);
      want[1]=battle_button(1,n);
      if(want[role])active_inputs[role]++;
   }
   set_local_pad(want[role]);
 }
 if(pc==addresses[8]){
   if(DebugMemRead32(0x803ff010)!=2){fprintf(stderr,"Native runtime not active at %u\n",staged);abort();}
   if(clock_active){
     native_compare();
     if(sl_stadium_clock_end(&clock_service)!=SL_OK||sl_stadium_clock_begin(&clock_service,clock_service.next_tick)!=SL_OK||
        sl_stadium_clock_end(&animation_service)!=SL_OK||sl_stadium_clock_begin(&animation_service,animation_service.next_tick)!=SL_OK)abort();
   }
   staged++;
 }
 if(pc==addresses[9] && mode!=0){
   int64_t *reg=DebugGetCPUDataPtr(M64P_CPU_REG_REG);
   if((uint32_t)reg[31]==0x80005af4){
     unsigned p0=readpad(0x800a7510),p1=readpad(0x800a7516);
     if(scene==23&&battle_hits[0]>0){
       semantic_local_polls++;
       uint32_t expected=winner_seen?0:raw_local;
       /* Native outcome may latch just before host's next frame observer. */
       if(DebugMemRead32(0x803ff020)==1)expected=0;
       if((role?p1:p0)!=expected||(role?p0:p1)!=0)substitute_errors++;
     }else{
       menu_polls++;
       if(p0!=network_pair[0]||p1!=network_pair[1]||link.exchanged!=menu_polls)substitute_errors++;
     }
     override_digest=(override_digest^p0)*UINT64_C(1099511628211);
     override_digest=(override_digest^p1)*UINT64_C(1099511628211);
     consumed++;
   }
 }
 if(pc==addresses[10]){
   trap_hit++;CoreDoCommand(M64CMD_STOP,0,NULL);
 }
 if(pc==addresses[1] && hits[1]==1){
   unsigned w=DebugMemRead32(pc);
   unsigned target=((pc+4)&0xf0000000)|((w&0x03ffffff)<<2);
   ram_call_matches=(w>>26==3 && (target==0x80058fd4 || target==0x80001370));
   pad_zero=(DebugMemRead32(0x80001370)==0 && DebugMemRead32(0x80001374)==0);
   w=DebugMemRead32(0x80001370);
   pad_trampoline=(w>>26==2 && ((0x80001374&0xf0000000)|((w&0x03ffffff)<<2))==0x80058fd4 && DebugMemRead32(0x80001374)==0);
 }
 if(DebugSetRunState(M64P_DBG_RUNSTATE_RUNNING)!=M64ERR_SUCCESS)abort();
}
static void dbg_vi(void){}

static void debug(void *p,int l,const char *s){(void)p;if(l<=2)fprintf(stderr,"core: %s\n",s);}
static void frame(unsigned n) {
    count=n+1;
    if(link.bridge_active&&!sl_emulator_link_bridge_idle(&link))abort();
    if(set_frame)set_frame(count);
    if(count>=60000)CoreDoCommand(M64CMD_STOP,0,NULL);
}
#define OK(x) do {m64p_error e=(x);if(e){fprintf(stderr,"%s failed %d\n",#x,e);return 1;}}while(0)
int main(int argc,char **argv){
 if(argc!=10)return 1;
 const char *delay=getenv("SL_MOCK_DELAY_OPS");if(delay){delay_ops=(unsigned)strtoul(delay,NULL,10);if(delay_ops>500)return 1;}
 const char *outage=getenv("SL_MOCK_OUTAGE_AT");if(outage&&*outage){outage_at=(unsigned)strtoul(outage,NULL,10);if(!outage_at||outage_at>1000)return 1;}

 mode=(unsigned)strtoul(argv[5],NULL,10);role=(unsigned)strtoul(argv[6],NULL,10);if(mode>4||role>1)return 1;
 if(argc==10){
   network_enabled=1;
   const char *regional=getenv("SL_STADIUM_REGIONAL_ROLE_FILE");
   unsigned local=(unsigned)strtoul(argv[7],NULL,10),peer=(unsigned)strtoul(argv[8],NULL,10);
   if(regional&&*regional){if(!sl_emulator_link_open_stadium_relay(&link,role,local,peer,argv[9],regional))return 1;}
   else if(!sl_emulator_link_open(&link,role,local,peer,argv[9]))return 1;
   sl_app_sender_init(&mock.sender,link.lockstep.session);
 }
 FILE *f=fopen(argv[1],"rb");if(!f)return 1;
 unsigned char *rom=malloc(33554432);
 if(!rom || fread(rom,1,33554432,f)!=33554432 || fgetc(f)!=EOF)return 1;
 fclose(f);
 OK(CoreStartup(0x020100,argv[2],argv[3],NULL,debug,NULL,NULL));
 m64p_handle cfg;OK(ConfigOpenSection("Core",&cfg));int cpu_mode=1,speed=0,enabled=1;
 OK(ConfigSetParameter(cfg,"EnableDebugger",M64TYPE_BOOL,&enabled));
 OK(DebugSetCallbacks(dbg_init,dbg_update,dbg_vi));
 OK(ConfigSetParameter(cfg,"OnScreenDisplay",M64TYPE_BOOL,&speed));
 OK(ConfigSetParameter(cfg,"R4300Emulator",M64TYPE_INT,&cpu_mode));
 OK(ConfigSetParameter(cfg,"SaveSRAMPath",M64TYPE_STRING,argv[2]));
 OK(ConfigSetParameter(cfg,"SaveStatePath",M64TYPE_STRING,argv[2]));
 OK(CoreDoCommand(M64CMD_ROM_OPEN,33554432,rom));free(rom);
 void *core=dlopen("libmupen64plus.so.2",RTLD_NOW|RTLD_GLOBAL);
 void *rsp=dlopen("./mupen64plus-rsp-hle.so",RTLD_NOW);
 if(!core||!rsp){fprintf(stderr,"dlopen: %s\n",dlerror());return 1;}
 ptr_PluginStartup start=(ptr_PluginStartup)dlsym(rsp,"PluginStartup");
 if(!start)return 1;
 OK(start(core,NULL,debug));

 void *gfx=dlopen("./mupen64plus-video-rice.so",RTLD_NOW);
 if(!gfx){fprintf(stderr,"dlopen: %s\n",dlerror());return 1;}
 start=(ptr_PluginStartup)dlsym(gfx,"PluginStartup");
 OK(start(core,NULL,debug));OK(CoreAttachPlugin(M64PLUGIN_GFX,gfx));
 void *input=dlopen(argv[4],RTLD_NOW);
 if(!input){fprintf(stderr,"dlopen: %s\n",dlerror());return 1;}
 start=(ptr_PluginStartup)dlsym(input,"PluginStartup");
 OK(start(core,NULL,debug));OK(CoreAttachPlugin(M64PLUGIN_INPUT,input));
 set_frame=(void(*)(unsigned))dlsym(input,"sl_set_frame");if(!set_frame)return 1;
 set_local_pad=(void(*)(uint32_t))dlsym(input,"sl_set_local_pad");if(!set_local_pad)return 1;
 void (*set_role)(unsigned)=(void(*)(unsigned))dlsym(input,"sl_set_role");if(!set_role)return 1;set_role(role);
 OK(CoreAttachPlugin(M64PLUGIN_RSP,rsp));
 OK(CoreDoCommand(M64CMD_CORE_STATE_SET,M64CORE_SPEED_LIMITER,&speed));
 OK(CoreDoCommand(M64CMD_SET_FRAME_CALLBACK,0,(void*)frame));
 OK(CoreDoCommand(M64CMD_EXECUTE,0,NULL));
 printf("Frames %u, controller entry %u, read call %u, SDK read %u, game poll %u, UI poll %u, Free Battle %u, trampoline %u; resident call match %u, zero pad %u, trampoline RAM match %u\n",count,hits[0],hits[1],hits[2],hits[3],hits[4],hits[5],hits[6],ram_call_matches,pad_zero,pad_trampoline);
 printf("Battle counts: frame %u phase %u turn %u process %u random %u accuracy %u AI %u winner %u, native clock %016llx phase digest %016llx\n",battle_hits[0],battle_hits[2],battle_hits[3],battle_hits[4],battle_hits[6],battle_hits[8],battle_hits[10],winner_seen,(unsigned long long)rng_digest,(unsigned long long)state_digest);
 printf("Nonzero active battle inputs role %u count %u\n",role,active_inputs[role]);
 printf("Distinct KO masks %02x/%02x replacement count %u/%u\n",ko_mask[0],ko_mask[1],replacements[0],replacements[1]);
 printf("HP initial %u/%u final %u/%u changes %u KOs %u returned %u\n",hp_initial[0],hp_initial[1],hp_last[0],hp_last[1],hp_changes,ko_seen,battle_returned);
 printf("Semantic menu polls %u local battle polls %u decisions %u original commits %u digest %016llx sent/dropped %u/%u\n",menu_polls,semantic_local_polls,semantic_events,actual_commits,(unsigned long long)action_digest,link.action_sent,link.action_dropped);
 printf("Mock SC64 reads %u writes %u native windows %u ACKs %u unlock words %u outcome/end events %u/%u\n",mock.reads,mock.writes,mock.windows,mock.acks,mock.keys,mock.outcomes,mock.ends);
 printf("Animation native draws %u digest %016llx additional AI draws %u\n",battle_hits[13],(unsigned long long)animation_digest,battle_hits[14]);
 printf("Native ROM seeded %u, independent state comparisons %u\n",native_seeded,native_checks);
 printf("Deterministic clock %016llx errors %u, network exchanges %u attempted %u drops %u received %u failures %u\n",(unsigned long long)deterministic_digest,clock_errors,link.exchanged,link.attempted,link.dropped,link.received,network_failed);
 printf("Team commits %u, Trainer_AddPokemon %u, battle entries %u\n",rental_hits[10],hits[26],hits[23]);
 printf("Raw controller samples %u, two port errors %u/%u, RA mismatches %u, digest %016llx\n",input_samples,pa1_errors,pa2_errors,return_mismatch,(unsigned long long)input_digest);
 printf("Override mode %u role %u, wrapper %u staged %u consumed %u errors %u pointer errors %u trap %u, digest %016llx\n",mode,role,hits[8],staged,consumed,substitute_errors,raw_pointer_errors,trap_hit,(unsigned long long)override_digest);
 OK(CoreDetachPlugin(M64PLUGIN_RSP));OK(CoreDetachPlugin(M64PLUGIN_INPUT));OK(CoreDetachPlugin(M64PLUGIN_GFX));
 OK(CoreDoCommand(M64CMD_ROM_CLOSE,0,NULL));OK(CoreShutdown());
 if(network_enabled)sl_emulator_link_close(&link);
 if(network_failed||clock_errors)return 2;
 if(outage_at)return outage_seen&&consumed==outage_at&&staged==outage_at+1&&!substitute_errors?0:2;
 return mode>=2?(trap_hit==1&&staged==50&&consumed==50&&substitute_errors==0?0:2):((count>=60000||battle_returned)&&substitute_errors==0&&raw_pointer_errors==0&&trap_hit==0?0:2);
}
