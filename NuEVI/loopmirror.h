#ifndef __LOOPMIRROR_H
#define __LOOPMIRROR_H

// The EWI's copy of the synth's looper state, for the looper light.
//
// The looper runs in the synth (RaspiSynth vitalsynth, looper.h) and the MIDI
// link is one way, so the EWI cannot ask it what it is doing. It does not
// need to: the synth's looper changes state only on the commands the EWI
// sends it, plus the loop filling up. LoopMirror replays the same rules on
// the same commands, with the same timings, so it stays in step - including
// the loop's length, which gives the moment each pass starts again.
//
// If the two ever disagree (the synth restarted, or a command was lost over
// the wireless link), double-tap then hold: both end up empty.
//
// Plain C++, no Arduino, so tools/looptest.cpp can run it.

#include <stdint.h>

enum LoopMirrorState : uint8_t {
    LOOPM_EMPTY = 0,
    LOOPM_RECORDING = 1,
    LOOPM_PLAYING = 2,
    LOOPM_OVERDUBBING = 3,
    LOOPM_STOPPED = 4,
};

// Commands, as sent in CC LOOP_CC.
#define LOOPM_TAP 1
#define LOOPM_DOUBLE 2
#define LOOPM_HOLD 3
#define LOOPM_CANCEL 4

// The synth's own limits (looper.h, vitalsynth.conf loop_max_seconds).
#define LOOPM_MAX_MS 60000UL // the loop closes itself when recording reaches this
#define LOOPM_MIN_MS 250UL   // shorter than this is a stray double press: no loop
#define LOOPM_PROV_MS 2000UL // a TAP can be taken back by DOUBLE/HOLD/CANCEL this long
#define LOOPM_UNDO_MS 240000UL // undo pool (loop_undo_seconds): depth = pool / loop length
#define LOOPM_MAX_LAYERS 32

// Loop volume (CC LOOP_VOL_CC, absolute): 3 dB steps from mute to +6 dB.
#define LOOPM_VOL_MIN_STEP -11 // silent
#define LOOPM_VOL_MAX_STEP 2   // +6 dB

struct LoopMirror {
    uint8_t state;
    uint32_t recStartMs; // recording began
    uint32_t lenMs;      // loop length, 0 = none
    uint32_t topMs;      // a moment the loop was at its top
    bool provActive;     // the last TAP may still be taken back
    uint8_t provPre;     // ... and the state before it
    uint32_t provAtMs;
    uint32_t undoAtMs; // last undo, for a flicker (0 = none)
    uint8_t layers;    // overdubs on the undo stack
    uint8_t depth;     // how many the synth can keep for this loop length
    bool dubbing;      // an overdub pass is open (not yet on the stack)
    int8_t volStep;    // loop volume, 3 dB steps from 0 dB; back to 0 on clear
};

void loopMirrorInit(LoopMirror *m);
void loopMirrorCommand(LoopMirror *m, uint8_t cmd, uint32_t nowMs);
// Call often: closes the loop when recording runs into the limit.
void loopMirrorService(LoopMirror *m, uint32_t nowMs);

// Loop volume one step up (dir > 0) or down; returns the CC value to send:
// 100 = 0 dB, 0.5 dB per unit, 0 = silent.
uint8_t loopMirrorVolume(LoopMirror *m, int8_t dir);

// Milliseconds since the loop was last at its top (PLAYING/OVERDUBBING).
uint32_t loopMirrorPhaseMs(const LoopMirror *m, uint32_t nowMs);

// The looper light, 0 off, 1 dim, 2 bright, or -1 nothing to show (empty):
//   recording    bright
//   overdubbing  bright, dark for a moment at the top of each pass
//   playing      dim, bright for a moment at the top of each pass
//   stopped      a short dim blink every second (a loop is kept)
//   undo         a quick flicker
int8_t loopMirrorLight(const LoopMirror *m, uint32_t nowMs);

#endif
