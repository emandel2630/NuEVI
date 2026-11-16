#ifndef __CHORDNAME_H
#define __CHORDNAME_H

// Names for the chord display: "A7" and "V7/ii", spelled for the key.
//
// Keys and roots are at concert pitch (what the chords are built from); the
// letter name is shown as the player fingers it, so pass the TRANSPOSE offset
// in semitones (written = concert - transpose). Roman numerals do not move.

#include <stddef.h>
#include <stdint.h>

#include "chordvoicer.h"

// Chord name in written pitch, spelled from the key's scale: "Ebmaj7",
// "F#m7b5", "Bbdim7", "C7sus". At most 6 characters + NUL (out >= 8).
void chordNameStr(uint8_t rootPc, ChordQuality quality, uint8_t key, int transpose, char *out, size_t n);

// Roman numeral relative to the key, jazz style: numerals against the MAJOR
// scale of the tonic in every key (so a minor key reads i, iim7b5, bIIImaj7,
// iv7, V7, bVImaj7, bVII7), upper case for major and dominant chords, lower
// case for minor and diminished. A dominant 7th that is not the key's own V7
// and resolves to one of its chords is named for its target: V7/vi, V7/IV.
// At most 7 characters + NUL (out >= 8).
void chordRomanStr(uint8_t rootPc, ChordQuality quality, uint8_t key, char *out, size_t n);

#endif
