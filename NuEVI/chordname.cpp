#include "chordname.h"

#include <string.h>

#include "keytracker.h"

// Natural pitch class of each letter C D E F G A B.
static const uint8_t LETTER_PC[7] = {0, 2, 4, 5, 7, 9, 11};
static const char LETTERS[7] = {'C', 'D', 'E', 'F', 'G', 'A', 'B'};

// Scale step (0 = 1st ... 6 = 7th) for each semitone above the tonic: the
// usual spelling of chromatic roots - b2 b3 #4 b6 b7.
static const uint8_t STEP_OF[12] = {0, 1, 1, 2, 2, 3, 3, 4, 5, 5, 6, 6};

static size_t append(char *out, size_t n, size_t at, const char *s) {
    while (*s && at + 1 < n)
        out[at++] = *s++;
    out[at] = 0;
    return at;
}

// Letter index of a key's tonic, from its display name ("Eb", "F#m" ...).
static uint8_t tonicLetter(uint8_t key) {
    const char c = keyName(key)[0];
    for (uint8_t i = 0; i < 7; i++)
        if (LETTERS[i] == c)
            return i;
    return 0;
}

// Spell pitch class pc in the written key: its letter follows from the scale
// step above the tonic, its accidental from the difference. A double
// accidental (rare chromatic roots in remote keys) falls back to a plain name.
static size_t spell(uint8_t pc, uint8_t writtenKey, char *out, size_t n) {
    static const char *const PLAIN[12] = {"C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
    const uint8_t tonic = writtenKey % 12;
    const uint8_t rel = (uint8_t)((pc + 12 - tonic) % 12);
    const uint8_t letter = (uint8_t)((tonicLetter(writtenKey) + STEP_OF[rel]) % 7);
    const uint8_t diff = (uint8_t)((pc + 12 - LETTER_PC[letter]) % 12);
    char name[4] = {LETTERS[letter], 0, 0, 0};
    if (diff == 1)
        name[1] = '#';
    else if (diff == 11)
        name[1] = 'b';
    else if (diff != 0)
        return append(out, n, 0, PLAIN[pc % 12]);
    return append(out, n, 0, name);
}

static const char *nameSuffix(ChordQuality q) {
    switch (q) {
    case CQ_MAJ7:
        return "maj7";
    case CQ_DOM7:
        return "7";
    case CQ_MIN7:
        return "m7";
    case CQ_M7B5:
        return "m7b5";
    case CQ_DIM7:
        return "dim7";
    case CQ_SUS7:
        return "7sus";
    case CQ_MIN:
        return "m";
    case CQ_DIM:
        return "dim";
    case CQ_SUS4:
        return "sus4";
    case CQ_MAJ:
    default:
        return "";
    }
}

void chordNameStr(uint8_t rootPc, ChordQuality quality, uint8_t key, int transpose, char *out, size_t n) {
    if (!n)
        return;
    const uint8_t writtenKey = keyTransposed(key, -transpose);
    const uint8_t writtenRoot = (uint8_t)(((int)rootPc - transpose % 12 + 24) % 12);
    size_t at = spell(writtenRoot, writtenKey, out, n);
    append(out, n, at, nameSuffix(quality));
}

static bool isMinorish(ChordQuality q) {
    return q == CQ_MIN7 || q == CQ_M7B5 || q == CQ_DIM7 || q == CQ_MIN || q == CQ_DIM;
}

// Numeral for a degree (semitones above the tonic), upper or lower case.
static size_t numeral(uint8_t degree, bool lower, char *out, size_t n, size_t at) {
    static const char *const UPPER[12] = {"I", "bII", "II", "bIII", "III", "IV", "#IV", "V", "bVI", "VI", "bVII", "VII"};
    char buf[6];
    const char *s = UPPER[degree % 12];
    uint8_t i = 0;
    for (; s[i] && i < sizeof buf - 1; i++)
        buf[i] = (lower && s[i] >= 'A' && s[i] <= 'Z') ? (char)(s[i] - 'A' + 'a') : s[i];
    buf[i] = 0;
    return append(out, n, at, buf);
}

static const char *romanSuffix(ChordQuality q) {
    switch (q) {
    case CQ_MAJ7:
        return "maj7";
    case CQ_DOM7:
    case CQ_MIN7:
        return "7";
    case CQ_M7B5:
        return "7b5"; // half-diminished: ii7b5
    case CQ_DIM7:
        return "o7";
    case CQ_DIM:
        return "o";
    case CQ_SUS7:
        return "7sus";
    case CQ_SUS4:
        return "sus4";
    default:
        return "";
    }
}

void chordRomanStr(uint8_t rootPc, ChordQuality quality, uint8_t key, char *out, size_t n) {
    if (!n)
        return;
    out[0] = 0;
    key %= KEY_ALL_COUNT;
    const uint8_t degree = (uint8_t)((rootPc % 12 + 12 - key % 12) % 12);

    // Secondary dominant: a dominant 7th that is not the key's own on that
    // root (and not the V7 itself), resolving a fifth down to a usable chord
    // of the key. Blues keys are dominant sevenths throughout, so never there.
    if (quality == CQ_DOM7 && !keyIsBlues(key) && degree != 7 &&
        keyChordQuality(key, rootPc, 1) != CQ_DOM7) {
        const uint8_t target = (uint8_t)((degree + 5) % 12);
        static const uint8_t MAJOR_SCALE[7] = {0, 2, 4, 5, 7, 9, 11};
        static const uint8_t MINOR_SCALE[7] = {0, 2, 3, 5, 7, 8, 10};
        const uint8_t *scale = keyIsMinor(key) ? MINOR_SCALE : MAJOR_SCALE;
        bool diatonic = false;
        for (uint8_t i = 0; i < 7; i++)
            diatonic |= scale[i] == target;
        const ChordQuality tq = keyChordQuality(key, (uint8_t)((key + target) % 12), 1);
        if (diatonic && target != 0 && tq != CQ_M7B5 && tq != CQ_DIM7) {
            size_t at = append(out, n, 0, "V7/");
            numeral(target, isMinorish(tq), out, n, at);
            return;
        }
    }
    size_t at = numeral(degree, isMinorish(quality), out, n, 0);
    append(out, n, at, romanSuffix(quality));
}
