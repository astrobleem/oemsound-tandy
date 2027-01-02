#include <stdio.h>
#include "STBANK.H"
#include "INSTR.H"

static unsigned checks, errors;
static void check(int ok)
{
    ++checks;
    if (!ok) ++errors;
}

static void row(unsigned bank, unsigned preset, int melodic)
{
    TVOICE voice;
    const LTP_U8 *curve;
    unsigned packed, sways, n, raw, audible_late = 0, moved = 0;
    LTP_U16 p, v;
    curve = StudioCurve(bank, preset, &packed, &sways);
    InstStart(&voice, preset, 0, 512, 0);
    voice.bank = (LTP_U8)bank;
    voice.modulation = 127;
    for (n = 0; n < 16; ++n) {
        raw = packed ? ((n & 1) ? curve[n/2] & 15 : curve[n/2] >> 4) : curve[n];
        InstRead(&voice, n, LTP_ENVELOPES | LTP_VIBRATO, &p, &v);
        check(raw == v);
        if (melodic && n >= 8 && raw < 15 && (n & 3)) {
            audible_late = 1;
            moved |= p != 512;
        }
    }
    if (audible_late) check(!!sways == !!moved);
    voice.modulation = 0;
    for (n = 8; n < 16; ++n) {
        InstRead(&voice, n, LTP_ENVELOPES | LTP_VIBRATO, &p, &v);
        check(p == 512);
    }
}

int main(void)
{
    unsigned bank, n, mapped;
    for (bank = INST_BANK_STAGE; bank <= INST_BANK_REFERENCE; ++bank) {
        for (n = 0; n < 128; ++n)
            row(bank, bank == INST_BANK_STAGE ? InstStagePreset(n) : InstReferencePreset(n), 1);
        for (n = 35; n <= 81; ++n) {
            mapped = bank == INST_BANK_STAGE ? InstStageDrum(n) : InstReferenceDrum(n);
            row(bank, mapped >> 3, 0);
        }
    }
    printf("Studio portable bank adapter: %u checks, %u errors\n", checks, errors);
    return errors != 0;
}
