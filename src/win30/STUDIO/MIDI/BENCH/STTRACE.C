/* Native C6 core regression: defines PORTABLE for the canonical engine;
 * otherwise uses Studio. Runs deterministic isolated programs, percussion,
 * modulation, held voices and bank switches on both speaker/folded sets. */
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "MIDISYN.H"
static LTP_U32 hash;
static unsigned observations;
#ifdef PORTABLE
static MSYN sets[2];
static void reset(unsigned bank){
 unsigned i;for(i=0;i<2;i++){MSReset(&sets[i]);MSSpeakerMode(&sets[i],i?2:1);MSBank(&sets[i],bank);}
}
static void bank(unsigned b){MSBank(&sets[0],b);MSBank(&sets[1],b);}
static void render(unsigned step){MSRender(&sets[0],step*55UL);MSRender(&sets[1],step*55UL);}
static void msg(unsigned step,unsigned status,unsigned a,unsigned b){
 LTP_U32 m=status|((LTP_U32)a<<8)|((LTP_U32)b<<16);MSMessageDeferred(&sets[0],step*55UL,m);MSMessageDeferred(&sets[1],step*55UL,m);
}
#else
static void reset(unsigned bank){MSReset(2,MS_SPEAKER);MSBank(bank);}
static void bank(unsigned b){MSBank(b);}
static void render(unsigned step){MSRender(step);}
static void msg(unsigned step,unsigned status,unsigned a,unsigned b){MSApply(step,status,a,b);}
#endif
static void add(unsigned x){hash=(hash^(x&255U))*16777619UL;hash=(hash^((x>>8)&255U))*16777619UL;}
static void obs(unsigned step){
 unsigned i,j;render(step);
#ifdef PORTABLE
 for(i=0;i<2;i++){
  for(j=0;j<3;j++){add(sets[i].volume[j]);add(sets[i].volume[j]<15?sets[i].p[j]:0);}
  add(sets[i].volume[3]);add(sets[i].volume[3]<15?sets[i].noise:0);add(sets[i].speakerDivisor);add(sets[i].speakerFallback);
 }
#else
 for(i=0;i<2;i++){
  for(j=0;j<3;j++){add(msSet[i].voice[j].volume);add(msSet[i].voice[j].volume<15?msSet[i].voice[j].p:0);}
  add(msSet[i].voice[3].volume);add(msSet[i].voice[3].volume<15?msNoise:0);add(msSet[i].speakerDivisor);add(msSet[i].speakerFallback);
 }
#endif
 observations++;
}
static void test(unsigned b,unsigned switchBank){
 unsigned n,t,v;hash=2166136261UL;observations=0;
 for(n=0;n<175;n++)for(v=1;v<=127;v+=63){
  reset(b);
  if(n<128){msg(0,0xc0,n,0);msg(0,0x90,60,v);}
  else msg(0,0x99,n-128+35,v);
  for(t=0;t<16;t++){
   if(t==4)msg(t,0xb0,1,127);
   if(t==6)msg(t,0xb9,7,64);
   if(t==10)msg(t,0xb0,121,0);
   if(t==12)bank(switchBank);
   obs(t);
  }
  if(n<128)msg(16,0x80,60,0);else msg(16,0x89,n-128+35,0);
  obs(16);
 }
 /* Held notes from different banks, explicit controller and pedal reset. */
 reset(b);msg(0,0xc0,38,0);msg(0,0x90,60,127);msg(0,0xb0,64,127);obs(0);
 msg(1,0x80,60,0);bank(switchBank);msg(1,0xc1,73,0);msg(1,0x91,64,127);msg(1,0x99,38,127);obs(1);
 for(t=2;t<16;t++){if(t==5)msg(t,0xb1,1,127);if(t==8)msg(t,0xb0,121,0);obs(t);}
}
int main(int argc,char **argv){
 unsigned b,passes=argc>1?atoi(argv[1]):1,max=argc>2?atoi(argv[2]):4,i;clock_t start;
 for(b=0;b<max;b++){
  start=clock();
  for(i=0;i<passes;i++)test(b,b^1U);
  printf("%u %08lX steps %u ticks %lu\n",b,(unsigned long)hash,observations,(unsigned long)(clock()-start));
 }
 return 0;
}
