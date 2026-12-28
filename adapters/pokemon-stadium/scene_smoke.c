#define M64P_CORE_PROTOTYPES
#include "m64p_frontend.h"
#include "m64p_common.h"
#include "m64p_config.h"
#include "m64p_debugger.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <dlfcn.h>
static unsigned count;
static unsigned mode,role,staged,consumed,substitute_errors,raw_pointer_errors,trap_hit;
static unsigned scene,scene_start,pending_loader;
static uint32_t want[2];
static uint64_t override_digest=UINT64_C(14695981039346656037);
static uint32_t readpad(unsigned p) {
 uint32_t r=0;for(unsigned i=0;i<4;i++)r=(r<<8)|DebugMemRead8(p+i);return r;
}

static void (*set_frame)(unsigned);
static uint64_t input_digest=UINT64_C(14695981039346656037);
static unsigned input_ptr,input_samples,pa1_errors,pa2_errors,return_mismatch;
static const unsigned addresses[]={0x80005ab0,0x80005ae4,0x80058fd4,0x800290d4,0x8002eec8,0x8002a08c,0x80001370,0x80005aec,0x80058da0,0x80005d48,0x8005b950,0x800293ec,0x80029848,0x80029944,0x80029be0,0x8002ae08,0x8002a690,0x84002ae8,0x80029f98,0x80029fd4,0x8002a010,0x8002a128,0x8002a198,0x8002a1d8,0x8002b720,0x8002b860,0x8002b8a8,0x80029040};
static unsigned hits[28], ram_call_matches, pad_zero, pad_trampoline;
static void dbg_init(void){
 for(unsigned i=0;i<28;i++)if(DebugBreakpointCommand(M64P_BKP_CMD_ADD_ADDR,addresses[i],NULL)<0)abort();
 if(DebugSetRunState(M64P_DBG_RUNSTATE_RUNNING)!=M64ERR_SUCCESS)abort();
}
static void dbg_update(unsigned pc){
 for(unsigned i=0;i<28;i++)if(pc==addresses[i]){hits[i]++;if((i>=11&&i<=23)||i==5){scene=i;scene_start=staged;if(i>=18&&i<=23)pending_loader=i;printf("Scene %u at frame %u sample %u\n",scene,count,staged);fflush(stdout);}else if(i>=24&&i<=26){if(hits[i]<=8){int64_t *r=DebugGetCPUDataPtr(M64P_CPU_REG_REG);printf("Setup call %u arg0 %u at sample %u\n",i,i==24?(unsigned)r[4]:0,staged);fflush(stdout);}}}
 if(pc==addresses[27] && pending_loader){
   int64_t *regs=DebugGetCPUDataPtr(M64P_CPU_REG_REG);
   printf("Relocated loader scene %u entry %08x at sample %u\n",pending_loader,(uint32_t)regs[2],staged);
   fflush(stdout);pending_loader=0;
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
   want[0]=(n>=140 && n%90<4?0x10000000:0)|(n>=140 && n%90>=45 && n%90<49?0x80000000:0);
   if(scene==12){
     unsigned elapsed=n-scene_start;
     want[0]=elapsed>=90&&elapsed<94?0x04000000:
        elapsed>=160&&elapsed<164?0x01000000:
        elapsed>=230&&elapsed<234?0x80000000:0;
   }
   if(scene==18 || scene==19 || scene==21 || scene==22){
      unsigned elapsed=n-scene_start;
      want[0]=elapsed>=80 && elapsed%60<4?0x80000000:0;
    }
    if(scene==20){
      unsigned elapsed=n-scene_start;
      want[0]=elapsed>=80 && elapsed%80<4?0x80000000:
        elapsed>=80 && elapsed%80>=40&&elapsed%80<44?0x04000000:0;
    }
    want[1]=(n>=300 && n%120<4?0x80000000:0)|((n&1)?0x05fb:0xfb05);
   if(scene>=18&&scene<=22)want[1]=want[0];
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
    if(set_frame)set_frame(count);
    if(count>=2600)CoreDoCommand(M64CMD_STOP,0,NULL);
}
#define OK(x) do {m64p_error e=(x);if(e){fprintf(stderr,"%s failed %d\n",#x,e);return 1;}}while(0)
int main(int argc,char **argv){
 if(argc!=7)return 1;
 mode=(unsigned)strtoul(argv[5],NULL,10);role=(unsigned)strtoul(argv[6],NULL,10);if(mode>4||role>1)return 1;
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
 printf("Raw controller samples %u, two port errors %u/%u, RA mismatches %u, digest %016llx\n",input_samples,pa1_errors,pa2_errors,return_mismatch,(unsigned long long)input_digest);
 printf("Override mode %u role %u, wrapper %u staged %u consumed %u errors %u pointer errors %u trap %u, digest %016llx\n",mode,role,hits[8],staged,consumed,substitute_errors,raw_pointer_errors,trap_hit,(unsigned long long)override_digest);
 OK(CoreDetachPlugin(M64PLUGIN_RSP));OK(CoreDetachPlugin(M64PLUGIN_INPUT));OK(CoreDetachPlugin(M64PLUGIN_GFX));
 OK(CoreDoCommand(M64CMD_ROM_CLOSE,0,NULL));OK(CoreShutdown());
 return mode>=2?(trap_hit==1&&staged==50&&consumed==50&&substitute_errors==0?0:2):(count>=2600&&substitute_errors==0&&raw_pointer_errors==0&&trap_hit==0?0:2);
}
