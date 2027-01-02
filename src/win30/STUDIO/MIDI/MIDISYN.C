/* SPDX-License-Identifier: MIT
   Copyright (c) 2026 OpenAI, for the published driver this comes from;
   Copyright (c) 2026 Windows XT contributors, for the changes.
   See MIDISYN.H. Foreground code only: no Windows, DOS or port access. */
#include "MIDISYN.H"
#include "LTMATH.H"
#include "PERIODS.H"
#include "PITNOTES.H"
#include "STBANK.H"

/* Attenuation for each 55 ms step after the note-on. Rows 0..10 are the
   Default bank with three drums at the end, rows 11..18 the Chamber bank. */
static const LTP_U8 curves[19][16] = {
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
 {0,1,3,5,7,9,10,10,10,10,10,10,10,10,10,10}, /* plucked keys */
 {7,5,3,2,1,0,0,0,0,0,0,0,0,0,0,0}, /* swelling organ */
 {0,1,2,4,6,7,8,8,8,8,8,8,8,8,8,8}, /* soft bass */
 {14,12,10,8,6,5,4,3,2,2,2,2,2,2,2,2}, /* slow pad */
 {9,6,4,2,1,0,0,1,1,1,1,1,1,1,1,1}, /* breathy reed */
 {0,0,1,3,5,6,6,6,6,6,6,6,6,6,6,6}, /* fading lead */
 {0,2,5,8,11,13,15,15,15,15,15,15,15,15,15,15}, /* mallet */
 {0,3,7,11,15,15,15,15,15,15,15,15,15,15,15,15} /* blip */
};
#define KICK 8
#define SNARE 9
#define HAT 10
#define CHAMBER 11

MSSET msSet[2];
LTP_U16 msNoise, msNews;
static MSSET *lastSet;
static LTP_U16 envelopes, vibrato, dirty;
static LTP_U16 chamber;
static LTP_U32 rendered;
static LTP_U16 bend[16];                /* 4096 is no bend */
static LTP_U8 gain[16], sustain[16], modulation[16], preset[16];
static LTP_U8 level[16], expression[16];
/* Only packed Reference rows need expansion; one tiny row per sounding PSG voice. */
static LTP_U8 expanded[2][4][16];
static const LTP_U8 *voiceCurve(MSSET *s,MSVOICE *v,const LTP_U8 *curve,LTP_U16 packed)
{
    LTP_U8 *row;unsigned i;
    if(!packed)return curve;
    row=expanded[s-msSet][v-s->voice];
    for(i=0;i<8;i++){row[i*2]=curve[i]>>4;row[i*2+1]=curve[i]&15;}
    return row;
}

static void silence(MSVOICE *v)
{
    if (v->volume != 15)
        msNews = 1;
    v->volume = v->base = 15;
    v->note = 0;
    v->released = 0;
}

static void speakerOff(MSSET *s)
{
    if (s->speakerDivisor || s->speakerFallback)
        msNews = 1;
    s->speakerNote = s->speakerDivisor = s->speakerBase = 0;
    s->speakerFallback = s->speakerReleased = 0;
}

void MSReset(LTP_U16 sets, LTP_U16 firstMode)
{
    MSSET *s;
    MSVOICE *v;
    LTP_U16 i;

    lastSet = &msSet[sets - 1];
    for (s = msSet; s <= &msSet[1]; ++s) {
        for (i = 0, v = s->voice; i < 4; ++i, ++v) {
            silence(v);
            v->key = v->age = v->period = v->p = 0;
            v->channel = i < 3 ? 0 : 9;
            v->changed = v->steady = v->sways = 0;
        }
        speakerOff(s);
        s->speakerChannel = s->counter = 0;
        s->mode = MS_FOLD;
    }
    msSet[0].mode = firstMode;
    for (i = 0; i < 16; ++i) {
        level[i] = expression[i] = 127;
        bend[i] = 4096;
        gain[i] = sustain[i] = modulation[i] = preset[i] = 0;
    }
    msNoise = 0;
    msNews = 1;
    chamber = 0;
    rendered = 0;
    dirty = 1;
    MSFlags(3);
}

void MSFlags(LTP_U16 flags)
{
    MSSET *s;
    LTP_U16 i;

    envelopes = flags & LTP_ENVELOPES;
    vibrato = flags & LTP_VIBRATO;
    for (s = msSet; s <= &msSet[1]; ++s)
        for (i = 0; i < 4; ++i)
            s->voice[i].changed = s->voice[i].note != 0;
    dirty = 1;
}

LTP_U16 MSBank(LTP_U16 bank)
{
    if (bank > MS_BANK_REFERENCE)
        return 1;
    chamber = bank;
    return 0;
}

/* The 55 ms step that ms falls into; seeds lie before the start. */
LTP_U32 MSStep(LTP_U32 ms)
{
    if ((LTP_I32)ms < 0)
        return 0UL - lt_div16(0UL - ms + 54UL, 55);
    return lt_div16(ms, 55);
}

/* What the speaker plays keeps its own pitch. If the timer cannot make it,
   the clock plays the folded set instead. */
static void speakerPitch(MSSET *s)
{
    LTP_U32 divisor;

    msNews = 1;
    s->speakerDivisor = s->speakerFallback = 0;
    if (!s->speakerNote || gain[s->speakerChannel] == 15)
        return;
    if (!s->speakerBase) {
        s->speakerFallback = 1;
        return;
    }
    if (bend[s->speakerChannel] == 4096) {
        s->speakerDivisor = s->speakerBase;
        return;
    }
    divisor = ((LTP_U32)s->speakerBase * bend[s->speakerChannel] + 2048UL) >> 12;
    if (!divisor || divisor > 65535UL) {
        s->speakerFallback = 1;
        return;
    }
    s->speakerDivisor = (LTP_U16)divisor;
}

static LTP_U16 bent(LTP_U16 period, LTP_U16 factor)
{
    LTP_U32 p = ((LTP_U32)period * factor + 2048UL) >> 12;

    return !p ? 1 : p > 1023UL ? 1023 : (LTP_U16)p;
}

/* A shallow triangle, eight steps per cycle, from the ninth step on. It grows
   with the divider, so that high notes do not warble. */
static LTP_U16 swayed(MSVOICE *v, LTP_U16 phase, LTP_U16 depth)
{
    int p = v->period, d = v->period >> 8;

    d += (LTP_U16)d * depth / 127U;
    switch (phase & 7) {
    case 1: case 3: p += d; break;
    case 2: p += d << 1; break;
    case 5: case 7: p -= d; break;
    case 6: p -= d << 1; break;
    }
    return p < 1 ? 1 : p > 1023 ? 1023 : p;
}

/* Pitch of a voice that is bent or can have vibrato. */
static void pitch(MSVOICE *v)
{
    LTP_U32 past = rendered - v->began;
    LTP_U16 p = v->period, depth = modulation[v->channel];

    if (v->sways && envelopes && (depth || (vibrato && v->sways==1))) {
        v->steady = 0;
        if (past >= 8UL)
            p = swayed(v, (LTP_U16)past, depth);
    }
    if (bend[v->channel] != 4096)
        p = bent(p, bend[v->channel]);
    if (v->p != p) {
        v->p = p;
        msNews = 1;
    }
}

/* Volume and pitch of one sounding voice at the step `rendered`. */
static void look(MSVOICE *v)
{
    LTP_U16 ended = 0;

    _asm {
        mov si, v
        mov [si].changed, 0
        mov [si].steady, 1
        mov cl, [si].base
        cmp envelopes, 0
        je louder
        mov ax, word ptr rendered
        mov dx, word ptr rendered + 2
        sub ax, word ptr [si].began
        sbb dx, word ptr [si].began + 2
        mov bx, 15
        jnz held
        cmp ax, bx
        jae held
        mov bx, ax
        mov [si].steady, 0
    held:
        mov di, [si].curve
        mov cl, [di + bx]
        cmp cl, 15
        jne sounds
        inc ended
        jmp done
    sounds:
        add cl, [si].velocity
        cmp cl, 15
        jbe based
        mov cl, 15
    based:
        mov [si].base, cl
    louder:
        mov bx, [si].channel
        add cl, gain[bx]
        cmp cl, 15
        jbe scaled
        mov cl, 15
    scaled:
        cmp cl, [si].volume
        je pitched
        mov [si].volume, cl
        mov msNews, 1
    pitched:
        mov ax, [si].period
        or ax, ax
        jz done                 ; the noise has no pitch
        shl bx, 1
        cmp bend[bx], 4096
        jne moving
        cmp [si].sways, 0
        jne moving
        cmp ax, [si].p
        je done
        mov [si].p, ax
        mov msNews, 1
        jmp done
    moving:
        push si
        call pitch
        pop si
    done:
    }
    if (ended)
        silence(v);
}

/* A voice falls silent with the pitch it had, even if its note began or was
   bent in the same moment. */
static void stop(MSVOICE *v)
{
    if (v->changed)
        look(v);
    silence(v);
}

#define VOICE_BYTES 26
#define SET_REST    16
typedef char VOICE_BYTES_IS_WRONG[sizeof(MSVOICE) == VOICE_BYTES ? 1 : -1];
typedef char SET_REST_IS_WRONG[sizeof(MSSET) - 4 * sizeof(MSVOICE) == SET_REST ? 1 : -1];
void MSRender(LTP_U32 step)
{
    LTP_U16 moved;

    moved = step != rendered;
    if (!moved && !dirty)
        return;
    rendered = step;
    dirty = 0;
    _asm {
        mov si, offset msSet
        mov dx, moved
    set:
        mov cx, 4
    voice:
        cmp [si].note, 0
        je skip
        cmp [si].changed, 0
        jne see
        or dx, dx
        jz skip
        cmp [si].steady, 0
        jne skip
    see:
        push cx
        push dx
        push si
        call look
        pop si
        pop dx
        pop cx
    skip:
        add si, VOICE_BYTES
        loop voice
        add si, SET_REST
        cmp si, lastSet
        jbe set
    }
}

/* A controller of the channel has changed: its voices need a new look. */
static void touch(LTP_U16 ch)
{
    MSSET *s;
    MSVOICE *v;

    for (s = msSet; s <= lastSet; ++s) {
        for (v = s->voice; v <= &s->voice[3]; ++v)
            if (v->note && v->channel == ch)
                v->changed = 1;
        if (s->speakerChannel == ch)
            speakerPitch(s);
    }
}

static void newGain(LTP_U16 ch)
{
    static const LTP_U8 threshold[14] = {113,90,71,57,45,36,28,23,18,14,11,9,7,6};
    LTP_U16 v = (level[ch] * expression[ch] + 63U) / 127U, i = 0;

    if (!v)
        i = 15;
    else
        while (i < 14 && v < threshold[i])
            ++i;
    gain[ch] = (LTP_U8)i;
}

static LTP_U16 bendFactor(LTP_U16 value)
{
    static const LTP_U16 factor[17] = {4598,4532,4467,4403,4340,4277,4216,4156,
        4096,4037,3979,3922,3866,3811,3756,3702,3649};
    LTP_U16 i = value >> 10, part = value & 1023U;
    LTP_I32 step;

    if (i >= 16U)
        return factor[16];
    step = (LTP_I32)factor[i + 1] - factor[i];
    return (LTP_U16)(factor[i] + step * (LTP_I32)part / 1024L);
}

/* Pedal up: let go of everything it held. */
static void lift(LTP_U16 ch)
{
    MSSET *s;
    MSVOICE *v;

    for (s = msSet; s <= lastSet; ++s) {
        for (v = s->voice; v <= &s->voice[3]; ++v)
            if (v->released && v->channel == ch)
                stop(v);
        if (s->speakerReleased && s->speakerChannel == ch)
            speakerOff(s);
    }
}

static void control(LTP_U16 ch, LTP_U16 a, LTP_U16 b)
{
    MSSET *s;
    MSVOICE *v;

    switch (a) {
    case 1:
        modulation[ch] = (LTP_U8)b;
        touch(ch);
        break;
    case 7:
    case 11:
        if (a == 7)
            level[ch] = (LTP_U8)b;
        else
            expression[ch] = (LTP_U8)b;
        newGain(ch);
        touch(ch);
        break;
    case 64:
        sustain[ch] = (LTP_U8)(b >= 64);
        if (b < 64)
            lift(ch);
        break;
    case 121:
        expression[ch] = 127;
        modulation[ch] = sustain[ch] = 0;
        bend[ch] = 4096;
        newGain(ch);
        lift(ch);
        touch(ch);
        break;
    case 120:
    case 123:
        for (s = msSet; s <= lastSet; ++s) {
            for (v = s->voice; v <= &s->voice[3]; ++v)
                if (v->note && v->channel == ch) {
                    if (a == 123 && sustain[ch])
                        v->released = 1;
                    else
                        stop(v);
                }
            if (s->speakerNote && s->speakerChannel == ch) {
                if (a == 123 && sustain[ch])
                    s->speakerReleased = 1;
                else
                    speakerOff(s);
            }
        }
        break;
    }
}

static void noteOff(LTP_U16 ch, LTP_U16 key)
{
    MSSET *s;
    MSVOICE *v;

    for (s = msSet; s <= lastSet; ++s) {
        if (ch == 9) {
            v = &s->voice[3];
            if (v->note == key) {
                if (sustain[9])
                    v->released = 1;
                else
                    stop(v);
            }
            continue;
        }
        if (s->speakerNote == key + 1 && s->speakerChannel == ch) {
            if (sustain[ch])
                s->speakerReleased = 1;
            else
                speakerOff(s);
        }
        for (v = s->voice; v < &s->voice[3]; ++v)
            if (v->note && v->key == key && v->channel == ch) {
                if (sustain[ch])
                    v->released = 1;
                else
                    stop(v);
            }
    }
}

static void speakerOn(MSSET *s, LTP_U16 key, LTP_U16 ch)
{
    s->speakerNote = key + 1;
    s->speakerChannel = ch;
    s->speakerBase = key < 14U ? 0 : pitNotes[key];
    s->speakerReleased = 0;
    speakerPitch(s);
}

/* All three tones are taken: first one that only the pedal holds, then the
   older of the two above the lowest key. */
static MSVOICE *steal(MSSET *s)
{
    MSVOICE *v, *last = &s->voice[2], *bass, *best = 0;
    LTP_U16 oldest = 65535U;

    for (v = s->voice; v <= last; ++v)
        if (v->released && (!best || v->age < oldest)) {
            best = v;
            oldest = v->age;
        }
    if (best)
        return best;
    bass = s->voice;
    for (v = s->voice + 1; v <= last; ++v)
        if (v->key < bass->key)
            bass = v;
    for (v = s->voice; v <= last; ++v)
        if (v != bass && (!best || v->age < oldest)) {
            best = v;
            oldest = v->age;
        }
    return best;
}

/* The age counter is full: 1, 2 and 3 say as much as large numbers. */
static void rank(MSSET *s)
{
    static LTP_U16 ranks[3];
    LTP_U16 i, j;

    for (i = 0; i < 3; ++i) {
        ranks[i] = 1;
        for (j = 0; j < 3; ++j)
            if (s->voice[j].age < s->voice[i].age)
                ++ranks[i];
    }
    for (i = 0; i < 3; ++i)
        s->voice[i].age = ranks[i];
    s->counter = 3;
}

static void drumOn(LTP_U32 step, LTP_U16 key, LTP_U16 volume)
{
    MSSET *s;
    MSVOICE *v;
    const LTP_U8 *curve;
    static unsigned packed,sways;
    unsigned mapped;

    packed=0; /* near outputs must be in DS, not the Win16 stack */
    if (chamber>=MS_BANK_STAGE) {
        mapped=chamber==MS_BANK_REFERENCE?InstReferenceDrum(key):InstStageDrum(key);
        msNoise=mapped&7U;
        curve=StudioCurve(chamber,mapped>>3,&packed,&sways);
    } else if (key == 35 || key == 36) {
        msNoise = 2;
        curve = curves[KICK];
    } else if (key == 42 || key == 44 || key == 46) {
        msNoise = 4;
        curve = curves[HAT];
    } else {
        msNoise = key == 38 || key == 40 ? 5 : 6;
        curve = curves[SNARE];
    }
    for (s = msSet; s <= lastSet; ++s) {
        v = &s->voice[3];
        v->note = key;
        v->base = v->velocity = (LTP_U8)volume;
        v->released = 0;
        v->began = step;
        v->curve = packed ? voiceCurve(s,v,curve,packed) : curve;
        v->changed = 1;
    }
}

static void noteOn(LTP_U32 step, LTP_U16 ch, LTP_U16 key, LTP_U16 volume)
{
    MSSET *s;
    MSVOICE *v, *free, *same;
    LTP_U16 pitch, period,group;
    static unsigned packed,sways;
    unsigned mapped;
    const LTP_U8 *curve;

    packed=0;
    for (pitch = key; pitch < 45U; pitch += 12U)
        ;
    period = periods[pitch];
    group=preset[ch]>>4;
    if (chamber>=MS_BANK_STAGE) {
        mapped=chamber==MS_BANK_REFERENCE?InstReferencePreset(preset[ch]):InstStagePreset(preset[ch]);
        curve=StudioCurve(chamber,mapped,&packed,&sways);
        if(sways)sways=2; /* new banks follow only explicit modulation */
    } else {
        curve=curves[chamber?group+CHAMBER:group];
        sways=group>=3&&group<=5;
    }
    for (s = msSet; s <= lastSet; ++s) {
        /* The table of speaker notes ends at 96. */
        if (s->mode == MS_SPEAKER && (key < 45 || (ch == 15 && key <= 96) ||
                (s->speakerNote == key + 1 && s->speakerChannel == ch))) {
            speakerOn(s, key, ch);
            continue;
        }
        free = same = 0;
        for (v = s->voice; v < &s->voice[3]; ++v) {
            if (!v->note) {
                if (!free)
                    free = v;
            } else if (v->key == key && v->channel == ch)
                same = v;
        }
        v = same ? same : free;
        if (!v) {
            if (s->mode == MS_SPEAKER && !s->speakerNote && key <= 96) {
                speakerOn(s, key, ch);
                continue;
            }
            v = steal(s);
        }
        if (s->counter == 65535U)
            rank(s);
        v->note = pitch;
        v->key = key;
        v->channel = ch;
        v->age = ++s->counter;
        v->period = period;
        v->base = v->velocity = (LTP_U8)volume;
        v->released = 0;
        v->began = step;
        v->curve = packed ? voiceCurve(s,v,curve,packed) : curve;
        v->sways = (LTP_U8)sways;
        v->changed = 1;
    }
}

void MSApply(LTP_U32 step, LTP_U16 status, LTP_U16 a, LTP_U16 b)
{
    LTP_U16 ch = status & 15;

    dirty = 1;
    switch (status >> 4) {
    case 9:
        if (b) {
            b = 14 - (b - 1) * 14 / 126;
            if (ch == 9)
                drumOn(step, a, b);
            else
                noteOn(step, ch, a, b);
            break;
        }
        /* a note-on without velocity ends the note */
    case 8:
        noteOff(ch, a);
        break;
    case 11:
        control(ch, a, b);
        break;
    case 12:
        preset[ch] = (LTP_U8)a;
        break;
    case 14:
        bend[ch] = bendFactor(a | (b << 7));
        touch(ch);
        break;
    }
}
