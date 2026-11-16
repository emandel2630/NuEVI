#ifndef __HARMONIZER_H
#define __HARMONIZER_H

// Melody harmonizer for CHORD FROM MEL: the fingered note is the melody, the
// TOP of the chord, and this picks the chord under it from the key.
//
// It works the way an arranger harmonizes a tune at sight, one note at a time
// with no look-ahead:
//   1. Keep the chord while the melody fits it. Harmony moves slower than the
//      melody; a chord change on every note is what made parallel root-position
//      chords sound wrong under "Here Comes the Bride".
//   2. When the melody leaves the chord, pick the key's chord that contains the
//      new note and follows best from the current one, scored with the usual
//      root progressions (V-I, ii-V, IV-V, I-IV, vi-ii ...; Piston's table of
//      common progressions), preferring I, IV and V.
//   3. At the start of a phrase, prefer the tonic.
//   4. A melody note outside the key gets the secondary dominant it is the 3rd
//      (F# in C: D7) or 7th of (Bb in C: C7), else a diminished 7th on it.
//   5. Passing notes keep the chord: a note of the scale a step (1 or 2
//      semitones) from the last melody note, when that one was a chord tone,
//      does not force a change - C D E over C is one chord, not C G7 C. Two
//      non-chord notes in a row do (the second one is not passing), and so
//      does a second passing note over the same chord.
// Blues keys use I7 IV7 V7 (i-7 iv-7 V7 in minor blues). There a melody note
// "fits" a chord as a chord tone, the chord's 9th or 13th (minor: 9th, 11th;
// minor-blues V7: b9, b13), or one of the key's blue notes - b3, b5, b7 of
// the tonic - which go over every chord of a blues.

#include <stdint.h>

#include "chordvoicer.h"

struct Harmonizer {
    uint8_t valid;   // a chord has been chosen since the reset
    uint8_t rootPc;  // current chord
    uint8_t quality; // ChordQuality
    uint8_t lastMelody; // previous melody pitch class, 0xFF = none (phrase start)
    uint8_t passing;    // 1 = the last note was kept over the chord as a passing note
    uint8_t passed;     // passing notes over the current chord (one is allowed)
};

void harmonizerReset(Harmonizer *h);

// Chord for melody pitch class melodyPc in key (0-47, see keytracker.h).
// sevenths: VOICING 7TH/JAZZ (else triads, with V still a dominant 7th).
// phraseStart: first note after a rest; prefers the tonic and never keeps the
// old chord just because it fits.
void harmonizerChoose(Harmonizer *h, uint8_t key, uint8_t melodyPc, bool sevenths, bool phraseStart,
                      uint8_t *rootPc, ChordQuality *quality);

// The player asked for a chord TYPE (CHANGE PLATES in PLAY MEL: up dominant
// 7, down minor 7, pinky major 7, pinky + up m7b5, pinky + down dim7): a chord
// of quality `want` that contains melodyPc, the one that suits the key and
// the progression best. The current chord is kept if it is of that type and
// fits. Scoring prefers the key's own chords of that type, then for a
// dominant one that resolves to a chord of the key (melody C in C: D7, V7/V),
// for a major one the borrowed bIII bVI bVII, for a dim7 the leading-tone
// vii-o7 or one a half step under a chord of the key; the melody as 3rd or 7th
// of a dominant; the usual root progressions from the current chord.
void harmonizerChooseTyped(Harmonizer *h, uint8_t key, uint8_t melodyPc, bool sevenths, ChordQuality want,
                           uint8_t *rootPc, ChordQuality *quality);

// The passing note melodyPc (h->passing) is being held: it is not passing
// after all. Harmonize it properly - usually a new chord under the held note.
void harmonizerResolve(Harmonizer *h, uint8_t key, uint8_t melodyPc, bool sevenths, uint8_t *rootPc,
                       ChordQuality *quality);

// True if melodyPc sounds right on top of the chord in this key: a chord tone,
// or for blues keys one of the blues tensions.
bool harmonizerFits(uint8_t key, uint8_t rootPc, ChordQuality quality, uint8_t melodyPc);

#endif
