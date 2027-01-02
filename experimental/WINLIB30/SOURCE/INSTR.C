/* Original 55 ms attenuation curves; no game data or interrupt code.
   Indexed snapshots make each update O(1), even after a long GUI stall. */
#include "INSTR.H"
static LTP_U8 curves[19][16]={
 {0,0,1,2,3,4,5,6,7,8,8,8,8,8,8,8}, /* keys */
 {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0}, /* organ */
 {0,0,1,1,2,2,3,3,4,4,5,5,5,5,5,5}, /* bass */
 {12,9,6,4,2,1,0,0,1,1,1,1,1,1,1,1}, /* pad */
 {4,2,1,0,0,1,1,1,2,2,2,2,2,2,2,2}, /* reed */
 {1,0,0,1,1,1,1,1,2,2,2,2,2,2,2,2}, /* lead */
 {0,2,4,5,6,7,8,9,10,11,12,13,14,15,15,15}, /* bell */
 {0,2,4,6,8,10,12,14,15,15,15,15,15,15,15,15}, /* hit */
 {1,2,4,7,10,13,15,15,15,15,15,15,15,15,15,15}, /* kick */
 {0,2,5,8,11,15,15,15,15,15,15,15,15,15,15,15}, /* snare */
 {2,6,10,15,15,15,15,15,15,15,15,15,15,15,15,15}, /* hat */
 /* Chamber bank (rows 11..18): same preset order. Peaks match Default;
    contrast is attack, decay and held level. 15 ends a voice anywhere. */
 {0,1,3,5,7,9,10,10,10,10,10,10,10,10,10,10}, /* plucked keys */
 {7,5,3,2,1,0,0,0,0,0,0,0,0,0,0,0}, /* swelling organ */
 {0,1,2,4,6,7,8,8,8,8,8,8,8,8,8,8}, /* soft bass */
 {14,12,10,8,6,5,4,3,2,2,2,2,2,2,2,2}, /* slow pad */
 {9,6,4,2,1,0,0,1,1,1,1,1,1,1,1,1}, /* breathy reed */
 {0,0,1,3,5,6,6,6,6,6,6,6,6,6,6,6}, /* fading lead */
 {0,2,5,8,11,13,15,15,15,15,15,15,15,15,15,15}, /* mallet */
 {0,3,7,11,15,15,15,15,15,15,15,15,15,15,15,15} /* blip */
};
/* Stage: 55 ms indexed attenuation contours, relative to note velocity.
 * A PSG has three square waves and one noise channel, not sample/GM timbres.
 * Select audible, distinct articulation for bass, leads, pads and attacks;
 * preserve the file's pitches, velocities, note lengths and timing.
 * Held tones do not decay to zero; MIDI release still gates each note.
 * Eight-bit table entries are native 0..15 (15 = off). */
enum { ST_KEYS,ST_BELL,ST_ORGAN,ST_PLUCK,ST_BASS,ST_SYN_BASS1,
       ST_SYN_BASS2,ST_PAD,ST_CHOIR,ST_REED,ST_SQUARE,ST_LEAD,
       ST_BASSLEAD,ST_HIT,ST_KICK,ST_SNARE,ST_CLAP,ST_E_SNARE,
       ST_CLOSEDHAT,ST_OPENHAT,ST_CRASH,ST_COUNT };
static const LTP_U8 stageCurve[ST_COUNT][16]={
 {0,1,2,3,4,5,6,6,6,6,6,6,6,6,6,6}, /* keys */
 {0,2,4,6,8,10,12,13,14,15,15,15,15,15,15,15}, /* bell */
 {2,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0}, /* organ */
 {0,2,4,5,6,7,7,7,7,7,7,7,7,7,7,7}, /* pluck */
 {0,1,2,3,4,4,4,4,4,4,4,4,4,4,4,4}, /* bass */
 {0,2,3,4,5,5,5,5,5,5,5,5,5,5,5,5}, /* synth bass 1: punch */
 {0,0,1,1,2,2,2,2,2,2,2,2,2,2,2,2}, /* synth bass 2: held */
 {5,4,3,2,1,0,0,1,1,1,1,1,1,1,1,1}, /* pad */
 {3,2,1,0,0,1,1,2,2,2,2,2,2,2,2,2}, /* choir */
 {2,0,0,0,1,1,1,2,2,2,2,2,2,2,2,2}, /* pipes / reed / brass */
 {2,0,0,0,0,1,1,1,1,1,1,1,1,1,1,1}, /* square lead: swell */
 {0,1,2,3,4,4,4,4,4,4,4,4,4,4,4,4}, /* synth lead: punch */
 {1,0,0,1,2,3,3,3,3,3,3,3,3,3,3,3}, /* bass + lead */
 {0,3,6,9,12,15,15,15,15,15,15,15,15,15,15,15},
 {0,4,9,14,15,15,15,15,15,15,15,15,15,15,15,15}, /* kick */
 {0,3,7,11,15,15,15,15,15,15,15,15,15,15,15,15}, /* snare */
 {1,5,9,13,15,15,15,15,15,15,15,15,15,15,15,15}, /* hand clap */
 {0,2,5,9,13,15,15,15,15,15,15,15,15,15,15,15}, /* electric snare */
 {0,9,15,15,15,15,15,15,15,15,15,15,15,15,15,15}, /* closed/pedal hat */
 {0,1,3,6,8,10,12,14,15,15,15,15,15,15,15,15}, /* open hat */
 {2,2,3,4,5,6,7,8,9,10,11,12,13,14,15,15} /* cymbal */
};
unsigned InstStagePreset(unsigned program)
{
    static const LTP_U8 family[16]={
      ST_KEYS,ST_BELL,ST_ORGAN,ST_PLUCK,ST_BASS,ST_PAD,ST_CHOIR,ST_REED,
      ST_REED,ST_REED,ST_LEAD,ST_PAD,ST_BELL,ST_PLUCK,ST_HIT,ST_HIT
    };
    if(program==38)return ST_SYN_BASS1;
    if(program==39)return ST_SYN_BASS2;
    if(program==80)return ST_SQUARE;
    if(program==87)return ST_BASSLEAD;
    return family[(program&127U)>>3];
}
unsigned InstStageDrum(unsigned note)
{
    /* Periodic slow noise for kick; white noise for snare/hat/cymbal.
     * Distinct decay and rate for the commonly used GM percussion keys.
     * This is a compact PSG approximation, not a waveform/sample bank. */
    switch(note){
      case 35:case 36:return ST_KICK*8U+2U;
      case 37:return ST_HIT*8U+5U;
      case 38:return ST_SNARE*8U+5U;
      case 39:return ST_CLAP*8U+4U;
      case 40:return ST_E_SNARE*8U+5U;
      case 42:case 44:return ST_CLOSEDHAT*8U+4U;
      case 46:return ST_OPENHAT*8U+4U;
      case 49:case 51:case 52:case 53:case 55:case 57:case 59:
        return ST_CRASH*8U+6U;
      default:return ST_HIT*8U+6U;
    }
}
/* Reference bank: reusable attenuation contours measured from the user's
 * existing paired MIDI/PSG material. No song events, pitches or durations are
 * stored here. The separate gm168 bank supplies designed PSG contours
 * for the gaps, without reclassifying them as measured material.
 * 55 ms renderer snapshots are coarse; MIDI note-off still controls release. */
enum { REF_STRINGS=ST_COUNT,REF_PAD,REF_OPENHAT,REF_PICKED,REF_COUNT };
static const LTP_U8 referenceCurve[REF_COUNT-ST_COUNT][16]={
 {0,0,1,1,3,3,2,2,2,2,2,2,3,3,2,2}, /* 50: immediate attack, held decay */
 {4,4,3,2,1,0,0,0,0,0,0,0,0,0,0,0}, /* 89: measured slow swell */
 {0,6,15,15,15,15,15,15,15,15,15,15,15,15,15,15}, /* 46: short white noise */
 {0,1,2,2,2,2,3,3,4,4,5,5,5,5,5,5} /* 25/27/30/33: shared measured taper */
};
#include "gm168.h"
typedef char reference_preset_fits[(REF_COUNT+168U<=256U)?1:-1];
/* Only called with a reference preset >= ST_COUNT. */
static unsigned referenceLevel(unsigned preset,unsigned n)
{
    unsigned b;
    if(preset<REF_COUNT)return referenceCurve[preset-ST_COUNT][n];
    if(preset>=REF_COUNT+168U)return 15U;
    b=gm168curve[preset-REF_COUNT][n>>1];
    return (n&1U)?(b&15U):(b>>4);
}
unsigned InstReferencePreset(unsigned program)
{
    if(program==50)return REF_STRINGS;
    if(program==89)return REF_PAD;
    if(program==25||program==27||program==30||program==33)return REF_PICKED;
    if(program<128U && gm168prog[program]<122U)
        return REF_COUNT+gm168prog[program];
    return InstStagePreset(program);
}
unsigned InstReferenceDrum(unsigned note)
{
    if(note==46)return REF_OPENHAT*8U+4U;
    if(note>=35U && note<=81U){
        unsigned row=gm168drum[note-35U];
        if(row>=122U && row<168U)
            return (REF_COUNT+row)*8U+gm168noise[note-35U];
    }
    return InstStageDrum(note);
}
static signed char motion[8]={0,1,2,1,0,-1,-2,-1};
void InstStart(TVOICE *v,unsigned preset,unsigned volume,
               unsigned period,LTP_U32 step)
{
    v->began=step;v->period=period;
    v->velocity=(LTP_U8)volume;v->preset=(LTP_U8)preset;v->bank=0;
}
int InstRead(TVOICE *v,LTP_U32 step,LTP_U16 flags,LTP_U16 *period,LTP_U16 *volume)
{
    LTP_U32 elapsed;unsigned n,a,depth;int delta,p;
    elapsed=step-v->began;n=elapsed>15UL?15:(unsigned)elapsed;
    if(v->bank==INST_BANK_REFERENCE && v->preset>=ST_COUNT){
        a=referenceLevel(v->preset,n);
    }else if(v->bank==INST_BANK_STAGE || v->bank==INST_BANK_REFERENCE){
        a=v->preset<ST_COUNT?stageCurve[v->preset][n]:15U;
    }else a=curves[v->bank?v->preset+11:v->preset][n];
    if(a==15){*volume=15;*period=v->period;return 0;}
    a+=v->velocity;*volume=a>15?15:a;p=v->period;
    if(elapsed>=8UL && (v->bank>=INST_BANK_STAGE ?
       /* Stage follows explicit modulation only: no added wobble on bass,
        * or on a lead/pad whose source has no modulation controller. */
       (v->modulation && (v->preset==ST_PAD || v->preset==ST_CHOIR ||
        v->preset==ST_REED || v->preset==ST_SQUARE ||
        v->preset==ST_LEAD || v->preset==ST_BASSLEAD ||
        (v->bank==INST_BANK_REFERENCE &&
         /* In ascending program order, Stage modulates PC 40..95. */
         (v->preset==REF_STRINGS || v->preset==REF_PAD ||
          (v->preset>=REF_COUNT+gm168prog[40] &&
           v->preset<=REF_COUNT+gm168prog[95]))))) :
       (((flags&LTP_VIBRATO) || v->modulation) &&
        (v->preset==3 || v->preset==4 || v->preset==5)))) {
        /* A shallow divider-proportional triangle, 8 ticks per cycle.
           Below divider 256 motion is zero, avoiding coarse high-note
           warble. Integer quantization makes exact cents note-dependent. */
        depth=(v->period>>8);
        depth+=depth*v->modulation/127U;
        delta=motion[(unsigned)elapsed&7];
        if(delta<0)p-=(-delta==2)?depth<<1:depth;
        else p+=(delta==2)?depth<<1:delta?depth:0;
    }
    if(p<1)p=1;if(p>1023)p=1023;*period=(LTP_U16)p;return 1;
}
