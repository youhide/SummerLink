#define M64P_PLUGIN_PROTOTYPES
#include "m64p_types.h"
#include "m64p_common.h"
#include "m64p_plugin.h"
#include <stddef.h>
static unsigned frame,role;
void sl_set_role(unsigned value){role=value;}
void sl_set_frame(unsigned next){frame=next;}
m64p_error PluginGetVersion(m64p_plugin_type *type,int *version,int *api,const char **name,int *caps){
 if(type)*type=M64PLUGIN_INPUT;
 if(version)*version=0x010000;
 if(api)*api=0x020100;
 if(name)*name="SummerLink scripted controllers";
 if(caps)*caps=0;
 return M64ERR_SUCCESS;
}
m64p_error PluginStartup(m64p_dynlib_handle core,void *ctx,void(*debug)(void*,int,const char*)){
 (void)core;(void)ctx;(void)debug;frame=0;return M64ERR_SUCCESS;
}
m64p_error PluginShutdown(void){return M64ERR_SUCCESS;}
int RomOpen(void){return 1;}
void RomClosed(void){}
void InitiateControllers(CONTROL_INFO info){
 for(int i=0;i<4;i++){info.Controls[i].Present=i<2;info.Controls[i].RawData=0;info.Controls[i].Plugin=PLUGIN_NONE;info.Controls[i].Type=CONT_TYPE_STANDARD;}
}
void GetKeys(int control,BUTTONS *keys){
 keys->Value=0;
 if((unsigned)control==role && frame>=140 && frame%90<4)keys->START_BUTTON=1;
 if((unsigned)control==role && frame>=140 && frame%90>=45 && frame%90<49)keys->A_BUTTON=1;
 if((unsigned)control!=role && control<2 && frame>=300 && frame%120<4)keys->A_BUTTON=1;
}
void ControllerCommand(int control,unsigned char *command){(void)control;(void)command;}
void ReadController(int control,unsigned char *command){(void)control;(void)command;}
void SDL_KeyDown(int mod,int sym){(void)mod;(void)sym;}
void SDL_KeyUp(int mod,int sym){(void)mod;(void)sym;}
void RenderCallback(void){}
