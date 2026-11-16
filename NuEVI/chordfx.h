#ifndef __CHORDFX_H
#define __CHORDFX_H

#include <stdint.h>

#include "chordvoicer.h"

// Chord performance effects: strum and arpeggiator.
//
// Sits between ChordPlayer and MIDI. Like chordvoicer and keytracker it is free
// of Arduino dependencies so tools/fxtest can drive it with a fake clock; it
// never reads the time itself, every call takes `now` in milliseconds.
//
// STRUM: the notes of a fresh chord go out one after another, lowest first,
// `strumMs` apart, instead of all at once. A note-off for a note that is still
// waiting simply cancels it, so a chord released or replaced mid-strum never
// leaves anything hanging.
//
// ARPEGGIATOR: the chord is held silently and its notes are played one at a
// time in a pattern, one per step. Roots and qualities can change underneath it
// while it runs; the pattern carries on through the new chord.

enum ChordArpMode : uint8_t {
    CHORD_ARP_OFF = 0,
    CHORD_ARP_UP = 1,
    CHORD_ARP_DOWN = 2,
    CHORD_ARP_UPDOWN = 3, // up then down, ends not repeated
    CHORD_ARP_RANDOM = 4, // never the same note twice in a row
    CHORD_ARP_COUNT = 5
};

#define CHORDFX_MAX_PENDING 8
#define CHORDFX_ARP_MAX (CHORD_MAX_VOICES * 3) // voices x octaves
#define CHORDFX_GATE_PCT 75                   // arp note length, % of a step

typedef void (*ChordFxOnFn)(uint8_t note, uint8_t velocity, void *user);
typedef void (*ChordFxOffFn)(uint8_t note, void *user);

struct ChordFx {
    uint8_t strumMs; // spacing between strummed notes; 0 = all at once

    // Strum queue: notes waiting to be sent.
    uint8_t pendCount;
    uint8_t pendNote[CHORDFX_MAX_PENDING];
    uint8_t pendVel[CHORDFX_MAX_PENDING];
    uint32_t pendDue[CHORDFX_MAX_PENDING];

    // Arpeggiator.
    uint8_t arpActive;
    uint8_t arpMode;
    uint8_t arpOneShot;  // play the pattern once and hold the last note
    uint8_t arpCount;    // notes in the expanded pattern
    uint8_t arpNotes[CHORDFX_ARP_MAX];
    uint16_t arpStepMs;
    uint16_t arpStep;    // steps played since the attack
    uint8_t arpVel;      // velocity for the next arp note (the firmware keeps it following breath)
    uint8_t arpNote;     // arp note sounding now, or CHORD_NONE
    uint8_t arpLastIdx;  // for RANDOM
    uint8_t arpHolding;  // one-shot reached its last note
    uint32_t arpNextMs;  // when the next step is due
    uint32_t arpOffMs;   // when the sounding arp note ends
    uint32_t rng;
};

void chordFxInit(ChordFx *fx);

// --- strum (arpeggiator off)

// A chord voice starts. order is its place in the attack: 0 for the first note
// of a fresh chord (and for every note of a revoice, which should not strum),
// 1 for the next, and so on. It sounds order * strumMs from now.
void chordFxNoteOn(ChordFx *fx, uint8_t note, uint8_t velocity, uint8_t order, uint32_t now,
                   ChordFxOnFn on, void *user);

// A chord voice ends. Cancels it if it has not been sent yet.
void chordFxNoteOff(ChordFx *fx, uint8_t note, ChordFxOffFn off, void *user);

// --- arpeggiator

// The held chord is now `chord`. fresh: a new attack, so the pattern restarts
// and the first note sounds at once. Otherwise (new root while blowing, roller
// move) the pattern and its timing carry on through the new notes.
// octaves 1-3 repeats the chord an octave up each time. oneShot plays the
// pattern once and then holds its last note until chordFxArpStop.
void chordFxArpStart(ChordFx *fx, const ChordVoicing *chord, uint8_t mode, uint8_t octaves,
                     uint16_t stepMs, uint8_t oneShot, uint8_t velocity, uint8_t fresh, uint32_t now,
                     ChordFxOnFn on, ChordFxOffFn off, void *user);

// Breath released: silence the arp.
void chordFxArpStop(ChordFx *fx, ChordFxOffFn off, void *user);

// --- both

// Call every loop: sends strummed notes that are due and runs the arpeggiator.
void chordFxService(ChordFx *fx, uint32_t now, ChordFxOnFn on, ChordFxOffFn off, void *user);

// Forget everything without sending MIDI - after an all-notes-off.
void chordFxForget(ChordFx *fx);

// Which pattern position step `step` plays, for a pattern of n notes.
// Exposed for the host harness. *rng and lastIdx only matter for RANDOM.
uint8_t chordArpIndex(uint8_t mode, uint8_t n, uint16_t step, uint8_t lastIdx, uint32_t *rng);

// Step length in ms for a tempo and a note value: div 0 = 1/8, 1 = 1/8 triplet,
// 2 = 1/16, 3 = 1/16 triplet.
uint16_t chordArpStepMs(uint16_t bpm, uint8_t div);

#endif
