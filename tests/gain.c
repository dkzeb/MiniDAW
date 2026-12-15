/* Deterministic native LV2 fixture: stereo gain, no allocations in run(). */
#include <lv2/core/lv2.h>
#include <stdlib.h>
typedef struct { float* ports[5]; } Gain;
static LV2_Handle instantiate(const LV2_Descriptor* d,double rate,const char* path,const LV2_Feature* const* features) {
    (void)d;(void)rate;(void)path;(void)features;return calloc(1,sizeof(Gain));
}
static void connect_port(LV2_Handle handle,uint32_t port,void* data) {if(port<5) ((Gain*)handle)->ports[port]=data;}
static void run(LV2_Handle handle,uint32_t frames) {
    Gain* g=(Gain*)handle;
    for(uint32_t i=0;i<frames;++i) {
        g->ports[2][i]=g->ports[0][i]*(*g->ports[4]);
        g->ports[3][i]=g->ports[1][i]*(*g->ports[4]);
    }
}
static void cleanup(LV2_Handle h) {free(h);}
static const LV2_Descriptor descriptor={"urn:minidaw:test-gain",instantiate,connect_port,NULL,run,NULL,cleanup,NULL};
LV2_SYMBOL_EXPORT const LV2_Descriptor* lv2_descriptor(uint32_t index) {return index==0?&descriptor:NULL;}
