#define M64P_CORE_PROTOTYPES
#include "m64p_frontend.h"
#include "m64p_common.h"
#include "m64p_config.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <dlfcn.h>
static unsigned count;
static void debug(void *p,int l,const char *s){(void)p;if(l<=2)fprintf(stderr,"core: %s\n",s);}
static void frame(unsigned n) {
    count=n+1;
    if(count>=120)CoreDoCommand(M64CMD_STOP,0,NULL);
}
#define OK(x) do {m64p_error e=(x);if(e){fprintf(stderr,"%s failed %d\n",#x,e);return 1;}}while(0)
int main(int argc,char **argv){
 if(argc!=4)return 1;
 FILE *f=fopen(argv[1],"rb");if(!f)return 1;
 unsigned char *rom=malloc(33554432);
 if(!rom || fread(rom,1,33554432,f)!=33554432 || fgetc(f)!=EOF)return 1;
 fclose(f);
 OK(CoreStartup(0x020100,argv[2],argv[3],NULL,debug,NULL,NULL));
 m64p_handle cfg;OK(ConfigOpenSection("Core",&cfg));int mode=2,speed=0;
 OK(ConfigSetParameter(cfg,"OnScreenDisplay",M64TYPE_BOOL,&speed));
 OK(ConfigSetParameter(cfg,"R4300Emulator",M64TYPE_INT,&mode));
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
 void *input=dlopen("./mupen64plus-input-sdl.so",RTLD_NOW);
 if(!input){fprintf(stderr,"dlopen: %s\n",dlerror());return 1;}
 start=(ptr_PluginStartup)dlsym(input,"PluginStartup");
 OK(start(core,NULL,debug));OK(CoreAttachPlugin(M64PLUGIN_INPUT,input));
 OK(CoreAttachPlugin(M64PLUGIN_RSP,rsp));
 OK(CoreDoCommand(M64CMD_CORE_STATE_SET,M64CORE_SPEED_LIMITER,&speed));
 OK(CoreDoCommand(M64CMD_SET_FRAME_CALLBACK,0,(void*)frame));
 OK(CoreDoCommand(M64CMD_EXECUTE,0,NULL));
 printf("Unmodified private ROM core frames: %u\n",count);
 OK(CoreDetachPlugin(M64PLUGIN_RSP));OK(CoreDetachPlugin(M64PLUGIN_INPUT));OK(CoreDetachPlugin(M64PLUGIN_GFX));
 OK(CoreDoCommand(M64CMD_ROM_CLOSE,0,NULL));OK(CoreShutdown());
 return count>=120?0:2;
}
