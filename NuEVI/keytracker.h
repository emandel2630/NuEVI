#ifndef __KEYTRACKER_H
#define __KEYTRACKER_H

#include <stdint.h>

#include "chordvoicer.h"

// Key tracker for chord mode with CHORD FROM = KEY, KEY FIND = AUTO or ARP.
//
// Free of Arduino/Teensy dependencies, like chordvoicer, so tools/keytest can
// drive it on the host. Nothing here allocates.
//
// Two ways the key gets decided:
//
// 1. Listening (follow = KEY_FOLLOW_AUTO). A running Krumhansl-Schmuckler key
//    finder: every note adds to a pitch-class salience histogram (a little per
//    onset, more the longer it is held), the histogram leaks away with a time
//    constant of a few phrases, and the key is whichever of the 24 major/minor
//    profiles it correlates with best. Melody notes use Temperley's profiles
//    (Kostka-Payne corpus), which separate keys better than the original
//    Krumhansl-Kessler ones when there are only a handful of notes to go on.
//    Chord roots (what the player fingers while comping) are kept in a second
//    histogram and matched against chord-root profiles instead - roots move by
//    fourths and fifths, and against melody profiles a plain ii-V-I-IV reads
//    as the minor key a fifth away. The two scores are blended by how much
//    evidence each histogram holds. A new key has to win by a margin on
//    consecutive notes before it is adopted (the hysteresis an HMM's switching
//    cost would give), so a passing chromatic note or a borrowed chord does
//    not flip it.
//
// 2. Declaring (always on). A quick arpeggiated triad or seventh chord at the
//    start of a phrase - from a rest, 3-4 notes, all one direction, each within
//    ARP_IOI_MS of the last - sets the key at once: its root becomes the tonic,
//    major or minor by its third. Any inversion counts. The histogram is then
//    reseeded with that key so listening does not immediately argue with it.
//
// Keys are numbered 0-23: tonic pitch class (C = 0), plus 12 for minor. The
// tracker only ever works in these. 24-47 are the same tonics as blues keys
// (24-35 blues, 36-47 minor blues): chosen by hand only, since a blues line
// reads as the major key a minor third up (C blues -> Eb) to any key finder.

#define KEY_COUNT 24
#define KEY_MINOR 12
#define KEY_BLUES 24
#define KEY_ALL_COUNT 48

static inline bool keyIsBlues(uint8_t key) {
    return key >= KEY_BLUES;
}
static inline bool keyIsMinor(uint8_t key) {
    return (key % KEY_COUNT) >= KEY_MINOR;
}
// The same kind of key (major, minor, blues, minor blues) moved by semitones.
static inline uint8_t keyTransposed(uint8_t key, int semitones) {
    const int tonic = ((key % 12) + semitones % 12 + 24) % 12;
    return (uint8_t)((key / 12) * 12 + tonic);
}

enum KeyFollow : uint8_t {
    KEY_FOLLOW_AUTO = 0, // listen to the melody and declared arpeggios
    KEY_FOLLOW_ARP = 1   // only an arpeggio (or the menu) changes the key
};

enum KeyChange : uint8_t {
    KEY_CHANGE_NONE = 0,
    KEY_CHANGE_AUTO = 1, // listening moved the key
    KEY_CHANGE_ARP = 2   // an arpeggio declared a key (possibly the same one)
};

#define KEY_ARP_MAX 4

#define KEY_SRC_MELODY 0
#define KEY_SRC_ROOT 1

struct KeyTracker {
    float salience[2][12];   // leaky, duration-weighted pitch-class histograms,
                             // [KEY_SRC_MELODY] melody notes, [KEY_SRC_ROOT] chord roots
    uint32_t lastDecayMs;    // time salience was last decayed to
    uint32_t lastOffMs;      // when the last note ended
    uint32_t heldSinceMs;    // onset of the note currently sounding
    int8_t heldPc;           // pitch class sounding now, or -1
    uint8_t heldSrc;         // KEY_SRC_* of the held note
    uint8_t key;             // current key, 0-23
    uint8_t established;     // 0 until listening or a declaration set the key
    uint8_t follow;          // KeyFollow
    uint8_t everPlayed;      // 0 until the first note
    int8_t challenger;       // key that is winning but not yet adopted, or -1
    uint8_t challengerCount; // consecutive notes it has been winning for
    // Recent onsets, oldest first, for arpeggio detection.
    uint8_t arpCount;
    uint8_t arpNote[KEY_ARP_MAX];
    uint32_t arpMs[KEY_ARP_MAX];
    uint8_t arpPhraseStart[KEY_ARP_MAX];
};

// key: the key to assume until the player establishes one.
void keyTrackerInit(KeyTracker *k, uint8_t key, uint8_t follow);

// A note started: a fresh attack, or a new fingering while still blowing.
// note is the MIDI note fingered; isRoot says whether it was played as a chord
// root (comping) or as a melody note.
KeyChange keyTrackerNoteOn(KeyTracker *k, uint8_t note, uint32_t nowMs, bool isRoot);

// The sounding note ended (breath released).
void keyTrackerNoteOff(KeyTracker *k, uint32_t nowMs);

// Set the key directly (menu), reseeding the histogram like a declaration.
void keyTrackerSetKey(KeyTracker *k, uint8_t key);

// Fit of the current evidence to a key, -1..1: Pearson correlation of each
// histogram with its profile, weighted by each histogram's mass. Exposed for
// the host harness.
float keyTrackerCorrelation(const KeyTracker *k, uint8_t key);

// The chord to build on rootPc in this key.
//
// Diatonic roots get the diatonic chord. With sevenths == 0, C major gives
// C Dm Em F G7 Am Bdim - triads, except that V is always a dominant seventh.
// With sevenths != 0: Cmaj7 Dm7 Em7 Fmaj7 G7 Am7 Bm7b5. Minor keys use natural
// minor with the harmonic-minor V7 (and vii dim): Am Bdim C Dm E7 F G.
//
// Chromatic roots get the chord they most often are in tonal music: bII, bIII,
// bVI and bVII major (bII7/bVII7 with sevenths), #iv diminished, and so on.
//
// Blues keys ignore sevenths - the blues is dominant sevenths:
//   C blues:       C7 Db7 Dm7 Eb7 Em7 F7 F#dim7 G7 Ab7 A7 Bb7 Bdim7
//   C minor blues: Cm7 Db7 Dm7b5 Ebmaj7 Edim7 Fm7 F#dim7 G7 Ab7 Am7b5 Bb7 Bdim7
ChordQuality keyChordQuality(uint8_t key, uint8_t rootPc, uint8_t sevenths);

// Short display name: "C", "F#", "Bb", "Am", "C#m", ... at most 3 characters.
// A blues key shows its tonic the same way ("C", "Cm"); the menu adds BLUES.
const char *keyName(uint8_t key);

#endif
