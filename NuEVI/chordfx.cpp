#include "chordfx.h"

// Wrap-safe "a is at or after b" for millisecond timestamps.
static inline bool reached(uint32_t now, uint32_t due) {
    return (int32_t)(now - due) >= 0;
}

void chordFxInit(ChordFx *fx) {
    fx->strumMs = 0;
    fx->pendCount = 0;
    fx->arpActive = 0;
    fx->arpMode = CHORD_ARP_OFF;
    fx->arpOneShot = 0;
    fx->arpCount = 0;
    fx->arpStepMs = 125;
    fx->arpStep = 0;
    fx->arpVel = 100;
    fx->arpNote = CHORD_NONE;
    fx->arpLastIdx = 0;
    fx->arpHolding = 0;
    fx->arpNextMs = 0;
    fx->arpOffMs = 0;
    fx->rng = 0x9E3779B9u;
}

// ------------------------------------------------------------------ strum

static int findPending(const ChordFx *fx, uint8_t note) {
    for (uint8_t i = 0; i < fx->pendCount; i++)
        if (fx->pendNote[i] == note)
            return i;
    return -1;
}

static void dropPending(ChordFx *fx, uint8_t i) {
    for (uint8_t j = i + 1; j < fx->pendCount; j++) {
        fx->pendNote[j - 1] = fx->pendNote[j];
        fx->pendVel[j - 1] = fx->pendVel[j];
        fx->pendDue[j - 1] = fx->pendDue[j];
    }
    fx->pendCount--;
}

void chordFxNoteOn(ChordFx *fx, uint8_t note, uint8_t velocity, uint8_t order, uint32_t now,
                   ChordFxOnFn on, void *user) {
    // A note already waiting is superseded, never doubled.
    const int p = findPending(fx, note);
    if (p >= 0)
        dropPending(fx, (uint8_t)p);
    if (fx->strumMs == 0 || order == 0 || fx->pendCount >= CHORDFX_MAX_PENDING) {
        on(note, velocity, user);
        return;
    }
    fx->pendNote[fx->pendCount] = note;
    fx->pendVel[fx->pendCount] = velocity;
    fx->pendDue[fx->pendCount] = now + (uint32_t)order * fx->strumMs;
    fx->pendCount++;
}

void chordFxNoteOff(ChordFx *fx, uint8_t note, ChordFxOffFn off, void *user) {
    const int p = findPending(fx, note);
    if (p >= 0) {
        dropPending(fx, (uint8_t)p); // never sent, so nothing to turn off
        return;
    }
    off(note, user);
}

// ------------------------------------------------------------- arpeggiator

uint16_t chordArpStepMs(uint16_t bpm, uint8_t div) {
    if (bpm < 20)
        bpm = 20;
    static const uint8_t perBeat[4] = {2, 3, 4, 6};
    const uint32_t beat = 60000u / bpm;
    uint32_t ms = beat / perBeat[div & 3];
    return (uint16_t)(ms < 20 ? 20 : ms);
}

static uint32_t xorshift(uint32_t *s) {
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *s = x ? x : 0x9E3779B9u;
    return *s;
}

uint8_t chordArpIndex(uint8_t mode, uint8_t n, uint16_t step, uint8_t lastIdx, uint32_t *rng) {
    if (n <= 1)
        return 0;
    switch (mode) {
    case CHORD_ARP_DOWN:
        return (uint8_t)(n - 1 - step % n);
    case CHORD_ARP_UPDOWN: {
        const uint16_t period = (uint16_t)(2 * n - 2);
        const uint16_t i = step % period;
        return (uint8_t)(i < n ? i : period - i);
    }
    case CHORD_ARP_RANDOM: {
        // Uniform over the other n-1 notes.
        uint8_t r = (uint8_t)(xorshift(rng) % (uint32_t)(n - 1));
        return (uint8_t)(r >= lastIdx ? r + 1 : r);
    }
    case CHORD_ARP_UP:
    default:
        return (uint8_t)(step % n);
    }
}

static void expandChord(ChordFx *fx, const ChordVoicing *chord, uint8_t octaves) {
    if (octaves < 1)
        octaves = 1;
    if (octaves > 3)
        octaves = 3;
    fx->arpCount = 0;
    for (uint8_t o = 0; o < octaves; o++)
        for (uint8_t i = 0; i < chord->count && fx->arpCount < CHORDFX_ARP_MAX; i++) {
            const int note = chord->notes[i] + 12 * o;
            if (note <= 127)
                fx->arpNotes[fx->arpCount++] = (uint8_t)note;
        }
}

static void arpStep(ChordFx *fx, uint32_t now, ChordFxOnFn on, ChordFxOffFn off, void *user) {
    if (fx->arpNote != CHORD_NONE) {
        off(fx->arpNote, user);
        fx->arpNote = CHORD_NONE;
    }
    if (fx->arpCount == 0)
        return;
    uint8_t idx;
    if (fx->arpOneShot) {
        idx = (fx->arpStep < fx->arpCount) ? (uint8_t)fx->arpStep : (uint8_t)(fx->arpCount - 1);
    } else {
        idx = chordArpIndex(fx->arpMode, fx->arpCount, fx->arpStep, fx->arpLastIdx, &fx->rng);
    }
    fx->arpLastIdx = idx;
    fx->arpNote = fx->arpNotes[idx];
    on(fx->arpNote, fx->arpVel, user);
    fx->arpStep++;

    if (fx->arpOneShot && idx == fx->arpCount - 1) {
        fx->arpHolding = 1; // hold the last note until the breath ends
        return;
    }
    fx->arpOffMs = now + (uint32_t)fx->arpStepMs * CHORDFX_GATE_PCT / 100;
    // Keep the grid, but never try to catch up on missed steps.
    fx->arpNextMs += fx->arpStepMs;
    if (reached(now, fx->arpNextMs))
        fx->arpNextMs = now + fx->arpStepMs;
}

void chordFxArpStart(ChordFx *fx, const ChordVoicing *chord, uint8_t mode, uint8_t octaves,
                     uint16_t stepMs, uint8_t oneShot, uint8_t velocity, uint8_t fresh, uint32_t now,
                     ChordFxOnFn on, ChordFxOffFn off, void *user) {
    fx->arpMode = mode;
    fx->arpOneShot = oneShot;
    fx->arpStepMs = stepMs < 20 ? 20 : stepMs;
    fx->arpVel = velocity;
    expandChord(fx, chord, oneShot ? 1 : octaves);
    if (fx->arpLastIdx >= fx->arpCount)
        fx->arpLastIdx = 0;
    if (fresh || !fx->arpActive) {
        fx->arpActive = 1;
        fx->arpHolding = 0;
        fx->arpStep = 0;
        fx->arpLastIdx = (mode == CHORD_ARP_RANDOM && fx->arpCount) ? (uint8_t)(fx->arpCount - 1) : 0;
        fx->arpNextMs = now;
        arpStep(fx, now, on, off, user); // the first note sounds with the attack
    } else if (fx->arpHolding && fx->arpNote != CHORD_NONE) {
        // One-shot holding a note that may no longer be in the chord: move it.
        off(fx->arpNote, user);
        fx->arpNote = fx->arpNotes[fx->arpCount ? fx->arpCount - 1 : 0];
        if (fx->arpCount)
            on(fx->arpNote, fx->arpVel, user);
        else
            fx->arpNote = CHORD_NONE;
    }
}

void chordFxArpStop(ChordFx *fx, ChordFxOffFn off, void *user) {
    if (fx->arpNote != CHORD_NONE)
        off(fx->arpNote, user);
    fx->arpNote = CHORD_NONE;
    fx->arpActive = 0;
    fx->arpHolding = 0;
}

// ------------------------------------------------------------------ both

void chordFxService(ChordFx *fx, uint32_t now, ChordFxOnFn on, ChordFxOffFn off, void *user) {
    // Strummed notes in due order (they were queued in order, so the first due
    // is always at the front).
    while (fx->pendCount && reached(now, fx->pendDue[0])) {
        const uint8_t note = fx->pendNote[0], vel = fx->pendVel[0];
        dropPending(fx, 0);
        on(note, vel, user);
    }
    if (!fx->arpActive || fx->arpHolding)
        return;
    if (fx->arpNote != CHORD_NONE && reached(now, fx->arpOffMs)) {
        off(fx->arpNote, user);
        fx->arpNote = CHORD_NONE;
    }
    if (reached(now, fx->arpNextMs))
        arpStep(fx, now, on, off, user);
}

void chordFxForget(ChordFx *fx) {
    fx->pendCount = 0;
    fx->arpActive = 0;
    fx->arpHolding = 0;
    fx->arpNote = CHORD_NONE;
}
