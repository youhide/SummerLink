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
static unsigned count,network_enabled,network_failed;
static unsigned pool_hits,loader_hits,dma_hits,cache_hits,probe_hits,marker_checks,loader_errors;
static const uint32_t loader_bp[]={0x800022c0,0x80053844,0x8004aef0,0x8005e510,0x803f0000,0x8005e224};
static sl_emulator_link link;
static sl_stadium_clock clock_service;
static unsigned clock_active,clock_errors,native_checks,native_seeded;
static const uint32_t native_entry[3]={0x8000b444,0x8000d984,0x8001b164};
static const uint32_t native_state[3]={0x80050cd4,0x80050dd4,0x800510f4};
static uint32_t jal(uint32_t p){return 0x0c000000u|((p>>2)&0x03ffffff);}
static void native_seed(uint32_t overlay){
    /* Original clock code and redirected calls already reside in the ROM.
       The authenticated fixture stages only the session-derived seed. */
    static const uint32_t calls[]={0x6f740,0x6f7f0,0x76940};
    for(unsigned i=0;i<3;i++){
      uint32_t pc=overlay+calls[i];
      if(DebugMemRead32(pc)!=jal(native_entry[i])){
        fprintf(stderr,"Unexpected resident clock call after relocation %08x\n",pc);abort();}
      if(DebugMemRead32(native_state[i])||DebugMemRead32(native_state[i]+4)){
        fprintf(stderr,"Clock state not pristine %08x\n",native_state[i]);abort();}
      DebugMemWrite32(native_state[i],clock_service.state[i]);
    }
    native_seeded=1;
}
static void native_compare(void){
    if(!native_seeded)return;
    for(unsigned i=0;i<3;i++){
        if(DebugMemRead32(native_state[i])!=clock_service.state[i]||
           DebugMemRead32(native_state[i]+4)!=clock_service.draws[i]){clock_errors++;abort();}
    }
    native_checks++;
}
static uint64_t deterministic_digest=UINT64_C(14695981039346656037);
static unsigned mode,role,staged,consumed,substitute_errors,raw_pointer_errors,trap_hit;
static unsigned scene,scene_start,pending_loader,team_base,handler,handler_start;
static const unsigned rental_offsets[]={0x2208,0x2284,0x23e4,0x2b1c,0x4e2c,0x7060,0xaa28,0xa2a8,0x7bf4,0x71b0,0x2ed8,0xc388,0xd77c,0xf89c};
static unsigned rental_hits[14];
static unsigned battle_base,battle_hits[13],winner_seen,battle_returned,ko_seen;
static const unsigned battle_offsets[]={0x0e88,0x0fbc,0x28734,0x20108,0x726d0,0x6f740,0x6f748,0x6f7f0,0x6f7f8,0x76940,0x76948,0xe1cc,0xf27c};
static uint64_t rng_digest=UINT64_C(14695981039346656037),state_digest=UINT64_C(14695981039346656037);
static uint32_t want[2];
static unsigned hp_seen[2],hp_initial[2],hp_last[2],hp_changes,active_inputs[2];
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
static uint32_t battle_button(unsigned side,unsigned n){
 static const uint32_t move_button[]={0x00080000,0x00010000,0x00040000,0x00020000};
 uint32_t state=active_state(side); if(!state || n%20>=3)return 0;
 unsigned option=DebugMemRead32(state+0x10);
 if(option==0)return 0x80000000;
 if(option==1){
   unsigned best=0,score=0;
   for(unsigned i=0;i<4;i++){
      unsigned move=DebugMemRead8(state+0x38+0x1f+i),pp=DebugMemRead8(state+0x38+0x32+i);
      if(!move || move>165 || !pp)continue;
      unsigned power=DebugMemRead8(0x80072c40+(move-1)*6+2);
      unsigned accuracy=DebugMemRead8(0x80072c40+(move-1)*6+4);
      unsigned points=power*(accuracy+1)+1;
      if(points>score){score=points;best=i;}
   }
   return move_button[best];
 }
 return 0;
}
static uint64_t override_digest=UINT64_C(14695981039346656037);
static uint32_t readpad(unsigned p) {
 uint32_t r=0;for(unsigned i=0;i<4;i++)r=(r<<8)|DebugMemRead8(p+i);return r;
}

static void (*set_frame)(unsigned);
static uint64_t input_digest=UINT64_C(14695981039346656037);
static unsigned input_ptr,input_samples,pa1_errors,pa2_errors,return_mismatch;
static const unsigned addresses[]={0x80005ab0,0x80005ae4,0x80058fd4,0x800290d4,0x8002eec8,0x8002a08c,0x80001370,0x80005aec,0x80058da0,0x80005d48,0x8005b950,0x800293ec,0x80029848,0x80029944,0x80029be0,0x8002ae08,0x8002a690,0x84002ae8,0x80029f98,0x80029fd4,0x8002a010,0x8002a128,0x8002a198,0x8002a1d8,0x8002b720,0x8002b860,0x8002b8a8,0x80029040,0x8002a018,0x8002a1e0};
static unsigned hits[30], ram_call_matches, pad_zero, pad_trampoline;
static void dbg_init(void){
 for(unsigned i=0;i<sizeof loader_bp/sizeof loader_bp[0];i++)if(DebugBreakpointCommand(M64P_BKP_CMD_ADD_ADDR,loader_bp[i],NULL)<0)abort();
 for(unsigned i=0;i<30;i++)if(DebugBreakpointCommand(M64P_BKP_CMD_ADD_ADDR,addresses[i],NULL)<0)abort();
 if(DebugSetRunState(M64P_DBG_RUNSTATE_RUNNING)!=M64ERR_SUCCESS)abort();
}
static void dbg_update(unsigned pc){
 if(pc==loader_bp[0]){
   int64_t *r=DebugGetCPUDataPtr(M64P_CPU_REG_REG);
   if((uint32_t)r[5]!=0x803f0000)loader_errors++;
   pool_hits++;
 }
 if(pc==loader_bp[1])loader_hits++;
 if(pc==loader_bp[2]){
   int64_t *r=DebugGetCPUDataPtr(M64P_CPU_REG_REG);
   if((uint32_t)r[4]==0x01fe2000){
       if((uint32_t)r[5]!=0x803f0000 || (uint32_t)r[6]!=0x100)loader_errors++;
       dma_hits++;
   }
 }
 if(pc==loader_bp[3]){
   int64_t *r=DebugGetCPUDataPtr(M64P_CPU_REG_REG);
   if((uint32_t)r[4]==0x803f0000){if((uint32_t)r[5]!=0x100)loader_errors++;cache_hits++;}
 }
 if(pc==loader_bp[4]){probe_hits++;if(!dma_hits||!cache_hits)loader_errors++;}
 if(pc==loader_bp[5]){
   if(DebugMemRead32(0x803f0080)!=0x534c5254)loader_errors++;
   printf("Runtime marker arrived at frame %u, pool %u DMA %u cache %u calls %u errors %u\n",count,pool_hits,dma_hits,cache_hits,probe_hits,loader_errors);fflush(stdout);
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
        sl_stadium_clock_begin(&clock_service,0)!=SL_OK)abort();
     clock_active=1;
     native_seed(battle_base);
     for(unsigned i=0;i<13;i++)if(DebugBreakpointCommand(M64P_BKP_CMD_ADD_ADDR,battle_base+battle_offsets[i],NULL)<0)abort();
   }
   pending_loader=0;
 }
 if(pc==addresses[29] && battle_base){
   native_compare();
   battle_returned=1;printf("Battle engine returned at sample %u\n",staged);fflush(stdout);
   for(unsigned i=0;i<13;i++)DebugBreakpointCommand(M64P_BKP_CMD_REMOVE_ADDR,battle_base+battle_offsets[i],NULL);
   battle_base=0;
   CoreDoCommand(M64CMD_STOP,0,NULL);
 }
 if(battle_base){
   for(unsigned i=0;i<13;i++)if(pc==battle_base+battle_offsets[i]){
     battle_hits[i]++;
     if(i==6||i==8||i==10){
       int64_t *regs=DebugGetCPUDataPtr(M64P_CPU_REG_REG);
       rng_digest=(rng_digest^(uint32_t)regs[2])*UINT64_C(1099511628211);
       uint32_t replacement;
       if(!clock_active||sl_stadium_clock_read(&clock_service,(sl_stadium_domain)(i==6?0:i==8?1:2),&replacement)!=SL_OK){clock_errors++;CoreDoCommand(M64CMD_STOP,0,NULL);}
       else {if((uint32_t)regs[2]!=replacement){fprintf(stderr,"Native Count divergence %08x != %08x\n",(uint32_t)regs[2],replacement);clock_errors++;abort();}native_compare();deterministic_digest=(deterministic_digest^replacement)*UINT64_C(1099511628211);}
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
             unsigned hp=DebugMemRead16(state+0x38+0x0c),maxhp=DebugMemRead16(state+0x38+0x28);
             if(maxhp && hp<=maxhp){
               if(!hp_seen[side]&&hp){hp_seen[side]=1;hp_initial[side]=hp;hp_last[side]=hp;printf("Initial display HP role %u HP %u max %u sample %u\n",side,hp,maxhp,staged);fflush(stdout);}
               if(hp_seen[side]&&hp!=hp_last[side]){hp_changes++;hp_last[side]=hp;if(hp==0)ko_seen++;printf("Battle HP change side %u HP %u at sample %u\n",side,hp,staged);fflush(stdout);}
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
   input_samples++;
 }
 if(pc==addresses[8] && mode>=2 && staged==50){
   if(mode==3)DebugMemWrite32(0x800005b0,staged+2);
   if(mode==4)DebugMemWrite32(0x800005b0,0);
 } else if(pc==addresses[8] && mode!=0){
   // Two global controller slots. Role-specific physical samples originate in
   // the input plugin, but this fixture supplies the same synchronized pair.
   if(DebugMemRead32(0x800005b0)!=staged || DebugMemRead32(0x800005bc)!=staged)substitute_errors++;
   unsigned n=++staged;
   if(clock_active){
     native_compare();
     if(sl_stadium_clock_end(&clock_service)!=SL_OK||sl_stadium_clock_begin(&clock_service,clock_service.next_tick)!=SL_OK){clock_errors++;CoreDoCommand(M64CMD_STOP,0,NULL);}
   }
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
     static const uint32_t buttons[]={0x40000000,0x80000000};
     unsigned t=n-scene_start;
     want[0]=0;
     if(t>=100 && (t-100)/40<2 && (t-100)%40<3)want[0]=buttons[(t-100)/40];
   }
   if(scene==20){
      unsigned elapsed=n-scene_start;
      want[0]=0;
      if(handler==0 || handler==5){if(elapsed>=80 && elapsed%60<3)want[0]=0x80000000;}
      else {
        unsigned t=n-handler_start;
        if(handler==7){
          if(rental_hits[8]>rental_hits[10]){if(t>=8&&t%40>=8&&t%40<11)want[0]=0x10000000;}
          else if(t>=8&&t%70>=8&&t%70<11)want[0]=0x04000000;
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
   if(network_enabled){
      uint32_t confirmed[2];
      if(!sl_emulator_link_exchange(&link,want[role],confirmed)){
         network_failed++;CoreDoCommand(M64CMD_STOP,0,NULL);DebugSetRunState(M64P_DBG_RUNSTATE_RUNNING);return;
      }
      want[0]=confirmed[0];want[1]=confirmed[1];
   }
   DebugMemWrite32(0x800005b4,want[0]);DebugMemWrite32(0x800005b8,want[1]);
   DebugMemWrite32(0x800005b0,n); // ready token published last
 }
 if(pc==addresses[9] && mode!=0){
   int64_t *reg=DebugGetCPUDataPtr(M64P_CPU_REG_REG);
   if((uint32_t)reg[31]==0x80005af4){
     unsigned p0=readpad(0x800a7510),p1=readpad(0x800a7516);
     if(p0!=want[0] || p1!=want[1] || DebugMemRead32(0x800005bc)!=staged)substitute_errors++;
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
    if(probe_hits){if(DebugMemRead32(0x803f0080)!=0x534c5254)loader_errors++;marker_checks++;}
    if(set_frame)set_frame(count);
    if(count>=18000)CoreDoCommand(M64CMD_STOP,0,NULL);
}
#define OK(x) do {m64p_error e=(x);if(e){fprintf(stderr,"%s failed %d\n",#x,e);return 1;}}while(0)
int main(int argc,char **argv){
 if(argc!=10)return 1;

 mode=(unsigned)strtoul(argv[5],NULL,10);role=(unsigned)strtoul(argv[6],NULL,10);if(mode>4||role>1)return 1;
 if(argc==10){
   network_enabled=1;
   if(!sl_emulator_link_open(&link,role,(unsigned)strtoul(argv[7],NULL,10),(unsigned)strtoul(argv[8],NULL,10),argv[9]))return 1;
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
 void (*set_role)(unsigned)=(void(*)(unsigned))dlsym(input,"sl_set_role");if(!set_role)return 1;set_role(role);
 OK(CoreAttachPlugin(M64PLUGIN_RSP,rsp));
 OK(CoreDoCommand(M64CMD_CORE_STATE_SET,M64CORE_SPEED_LIMITER,&speed));
 OK(CoreDoCommand(M64CMD_SET_FRAME_CALLBACK,0,(void*)frame));
 OK(CoreDoCommand(M64CMD_EXECUTE,0,NULL));
 printf("Frames %u, controller entry %u, read call %u, SDK read %u, game poll %u, UI poll %u, Free Battle %u, trampoline %u; resident call match %u, zero pad %u, trampoline RAM match %u\n",count,hits[0],hits[1],hits[2],hits[3],hits[4],hits[5],hits[6],ram_call_matches,pad_zero,pad_trampoline);
 printf("Battle counts: frame %u phase %u turn %u process %u random %u accuracy %u AI %u winner %u, native clock %016llx phase digest %016llx\n",battle_hits[0],battle_hits[2],battle_hits[3],battle_hits[4],battle_hits[6],battle_hits[8],battle_hits[10],winner_seen,(unsigned long long)rng_digest,(unsigned long long)state_digest);
 printf("Nonzero active battle inputs role %u count %u\n",role,active_inputs[role]);
 printf("HP initial %u/%u final %u/%u changes %u KOs %u returned %u\n",hp_initial[0],hp_initial[1],hp_last[0],hp_last[1],hp_changes,ko_seen,battle_returned);
 printf("Runtime loader pool %u entry %u DMA %u cache %u probe %u marker checks %u errors %u\n",pool_hits,loader_hits,dma_hits,cache_hits,probe_hits,marker_checks,loader_errors);
 printf("Native ROM seeded %u, independent state comparisons %u\n",native_seeded,native_checks);
 printf("Deterministic clock %016llx errors %u, network exchanges %u attempted %u drops %u received %u failures %u\n",(unsigned long long)deterministic_digest,clock_errors,link.exchanged,link.attempted,link.dropped,link.received,network_failed);
 printf("Team commits %u, Trainer_AddPokemon %u, battle entries %u\n",rental_hits[10],hits[26],hits[23]);
 printf("Raw controller samples %u, two port errors %u/%u, RA mismatches %u, digest %016llx\n",input_samples,pa1_errors,pa2_errors,return_mismatch,(unsigned long long)input_digest);
 printf("Override mode %u role %u, wrapper %u staged %u consumed %u errors %u pointer errors %u trap %u, digest %016llx\n",mode,role,hits[8],staged,consumed,substitute_errors,raw_pointer_errors,trap_hit,(unsigned long long)override_digest);
 OK(CoreDetachPlugin(M64PLUGIN_RSP));OK(CoreDetachPlugin(M64PLUGIN_INPUT));OK(CoreDetachPlugin(M64PLUGIN_GFX));
 OK(CoreDoCommand(M64CMD_ROM_CLOSE,0,NULL));OK(CoreShutdown());
 if(network_enabled)sl_emulator_link_close(&link);
 if(network_failed||clock_errors||loader_errors||!pool_hits||!loader_hits||!dma_hits||!cache_hits||!probe_hits||!marker_checks)return 2;
 return mode>=2?(trap_hit==1&&staged==50&&consumed==50&&substitute_errors==0?0:2):((count>=18000||battle_returned)&&substitute_errors==0&&raw_pointer_errors==0&&trap_hit==0?0:2);
}
