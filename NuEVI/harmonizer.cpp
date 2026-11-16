#include "harmonizer.h"

#include "keytracker.h"

// Scale degrees (semitones above the tonic) the diatonic chords are built on.
static const uint8_t SCALE[2][7] = {
    {0, 2, 4, 5, 7, 9, 11}, // major: I ii iii IV V vi vii
    {0, 2, 3, 5, 7, 8, 10}, // natural minor: i ii III iv V VI VII
};

// How well the root progression from degree [from] to degree [to] works, 0-3,
// after Piston's table of usual root progressions: V-I, ii-V, IV-V and vi-ii
// are the backbone; iii and vii lead into vi and I.
static const uint8_t PROGRESSION[7][7] = {
    //  I  ii iii IV  V  vi vii      from
    {0, 2, 1, 3, 3, 2, 1}, // I
    {1, 0, 0, 1, 3, 0, 2}, // ii
    {0, 1, 0, 2, 1, 3, 0}, // iii
    {2, 2, 0, 0, 3, 1, 1}, // IV
    {3, 0, 1, 1, 0, 2, 0}, // V
    {1, 3, 1, 3, 2, 0, 0}, // vi
    {3, 0, 1, 0, 1, 1, 0}, // vii
};

// Blues: I IV V, scored among themselves.
static const uint8_t BLUES_ROOTS[3] = {0, 5, 7};
static const uint8_t BLUES_PROGRESSION[3][3] = {
    {0, 3, 2}, // from I: to IV, to V
    {3, 0, 2}, // from IV
    {3, 2, 0}, // from V
};

void harmonizerReset(Harmonizer *h) {
    h->valid = 0;
    h->rootPc = 0;
    h->quality = CQ_MAJ;
    h->lastMelody = 0xFF;
    h->passing = 0;
    h->passed = 0;
}

// Which chord tone melodyPc is (0 root, 1 3rd, 2 5th, 3 7th), or -1.
static int toneRole(uint8_t rootPc, ChordQuality q, uint8_t melodyPc) {
    int8_t iv[4];
    const uint8_t n = chordQualityTones(q, iv);
    for (uint8_t i = 0; i < n; i++)
        if ((rootPc + iv[i]) % 12 == melodyPc)
            return i;
    return -1;
}

bool harmonizerFits(uint8_t key, uint8_t rootPc, ChordQuality quality, uint8_t melodyPc) {
    rootPc %= 12;
    melodyPc %= 12;
    if (toneRole(rootPc, quality, melodyPc) >= 0)
        return true;
    if (!keyIsBlues(key))
        return false;
    // The key's blue notes - b3, b5, b7 of the TONIC - go over every chord
    // of a blues (Eb, Gb and Bb in C, whether the band is on C7, F7 or G7).
    const uint8_t fromTonic = (uint8_t)((melodyPc + 12 - key % 12) % 12);
    if (fromTonic == 3 || fromTonic == 6 || fromTonic == 10)
        return true;
    // Plus the chord's own tensions, as intervals above its root.
    const uint8_t iv = (uint8_t)((melodyPc + 12 - rootPc) % 12);
    switch (quality) {
    case CQ_DOM7:
        // 9, 13; on a minor-blues V7 the altered b9 and b13 instead.
        return keyIsMinor(key) ? (iv == 1 || iv == 8) : (iv == 2 || iv == 9);
    case CQ_MIN7:
        return iv == 2 || iv == 5; // 9, 11
    default:
        return false;
    }
}

static int degreeOf(const uint8_t *scale, uint8_t rel) {
    for (uint8_t d = 0; d < 7; d++)
        if (scale[d] == rel)
            return d;
    return -1;
}

static void chooseBlues(Harmonizer *h, uint8_t key, uint8_t melodyPc, bool phraseStart, uint8_t *rootPc,
                        ChordQuality *quality) {
    const uint8_t tonic = key % 12;
    int from = -1;
    if (h->valid && !phraseStart)
        for (uint8_t i = 0; i < 3; i++)
            if ((tonic + BLUES_ROOTS[i]) % 12 == h->rootPc)
                from = i;
    int best = -1, bestScore = -100;
    for (uint8_t i = 0; i < 3; i++) {
        const uint8_t r = (uint8_t)((tonic + BLUES_ROOTS[i]) % 12);
        const ChordQuality q = keyChordQuality(key, r, 1);
        if (!harmonizerFits(key, r, q, melodyPc))
            continue;
        int score = (from >= 0) ? BLUES_PROGRESSION[from][i] : (i == 0 ? 3 : 0);
        if (toneRole(r, q, melodyPc) >= 0)
            score += 1; // a chord tone beats a tension when both fit
        if (score > bestScore) {
            bestScore = score;
            best = i;
        }
    }
    if (best < 0) {
        // The few notes no blues chord takes (Db and Ab in C blues): a passing
        // diminished 7th built on the melody.
        *rootPc = melodyPc;
        *quality = CQ_DIM7;
        return;
    }
    *rootPc = (uint8_t)((tonic + BLUES_ROOTS[best]) % 12);
    *quality = keyChordQuality(key, *rootPc, 1);
}

static void chooseTonal(Harmonizer *h, uint8_t key, uint8_t melodyPc, bool sevenths, bool phraseStart,
                        uint8_t *rootPc, ChordQuality *quality) {
    const uint8_t tonic = key % 12;
    const uint8_t *scale = SCALE[keyIsMinor(key) ? 1 : 0];

    // Where we are coming from: a diatonic degree, a chromatic chord (which
    // wants to resolve a fifth down), or nowhere (phrase start).
    int from = -1;
    int resolveTo = -1;
    if (h->valid && !phraseStart) {
        from = degreeOf(scale, (uint8_t)((h->rootPc + 12 - tonic) % 12));
        // A dominant 7th the key does not have on that root (E7 in C, where
        // the diatonic chord is Em) is a secondary dominant: it wants its target.
        if (from >= 0 && h->quality == CQ_DOM7 && keyChordQuality(key, h->rootPc, 1) != CQ_DOM7)
            from = -1;
        if (from < 0)
            resolveTo = (h->rootPc + 5) % 12;
    }

    int best = -1, bestScore = -100;
    for (uint8_t d = 0; d < 7; d++) {
        const uint8_t r = (uint8_t)((tonic + scale[d]) % 12);
        const ChordQuality q = keyChordQuality(key, r, sevenths ? 1 : 0);
        const int role = toneRole(r, q, melodyPc);
        if (role < 0)
            continue;
        int score;
        if (from >= 0)
            score = PROGRESSION[from][d];
        else if (resolveTo >= 0)
            score = (r == resolveTo) ? 4 : 1;
        else
            score = (d == 0) ? 3 : 0; // phrase start: home
        if (d == 0 || d == 3 || d == 4)
            score += 1; // I, IV, V carry a tune
        if (d == 6)
            score -= 1; // the diminished chord sounds odd as a melody harmony
        if (role == 3)
            score -= 1; // melody on the 7th: fine, but a triad tone is plainer
        if (score > bestScore) {
            bestScore = score;
            best = d;
        }
    }
    if (best >= 0) {
        *rootPc = (uint8_t)((tonic + scale[best]) % 12);
        *quality = keyChordQuality(key, *rootPc, sevenths ? 1 : 0);
        return;
    }

    // Outside the key: a secondary dominant whose 3rd, then whose 7th, the
    // melody is - if it resolves to a usable diatonic chord (not the
    // diminished one).
    static const uint8_t AS[2] = {4, 10}; // melody as 3rd, as 7th
    for (uint8_t a = 0; a < 2; a++) {
        const uint8_t r = (uint8_t)((melodyPc + 12 - AS[a]) % 12);
        const uint8_t target = (uint8_t)((r + 5) % 12);
        const int td = degreeOf(scale, (uint8_t)((target + 12 - tonic) % 12));
        if (td < 0)
            continue;
        const ChordQuality tq = keyChordQuality(key, target, 1);
        if (tq == CQ_M7B5 || tq == CQ_DIM7 || tq == CQ_DIM)
            continue;
        *rootPc = r;
        *quality = CQ_DOM7;
        return;
    }
    *rootPc = melodyPc;
    *quality = CQ_DIM7;
}

void harmonizerChooseTyped(Harmonizer *h, uint8_t key, uint8_t melodyPc, bool sevenths, ChordQuality want,
                           uint8_t *rootPc, ChordQuality *quality) {
    key %= KEY_ALL_COUNT;
    melodyPc %= 12;
    h->lastMelody = melodyPc;
    h->passing = 0;
    if (h->valid && h->quality == (uint8_t)want && toneRole(h->rootPc, want, melodyPc) >= 0) {
        *rootPc = h->rootPc;
        *quality = want;
        return;
    }
    const uint8_t tonic = key % 12;
    const uint8_t *scale = SCALE[keyIsMinor(key) ? 1 : 0];
    const int from = h->valid ? degreeOf(scale, (uint8_t)((h->rootPc + 12 - tonic) % 12)) : -1;
    int best = -1, bestScore = -1000;
    for (uint8_t r = 0; r < 12; r++) {
        const int role = toneRole(r, want, melodyPc);
        if (role < 0)
            continue;
        const uint8_t rel = (uint8_t)((r + 12 - tonic) % 12);
        const int deg = degreeOf(scale, rel);
        const bool own = keyChordQuality(key, r, 1) == want && (deg >= 0 || keyIsBlues(key));
        int score = own ? 6 : 0;
        switch (want) {
        case CQ_DOM7: {
            // Leads somewhere: a fifth down onto a usable chord of the key.
            const uint8_t target = (uint8_t)((r + 5) % 12);
            const int td = degreeOf(scale, (uint8_t)((target + 12 - tonic) % 12));
            const ChordQuality tq = keyChordQuality(key, target, 1);
            if (td >= 0 && tq != CQ_M7B5 && tq != CQ_DIM7)
                score += 4;
            if (role == 1 || role == 3)
                score += 1; // the melody on the 3rd or 7th says "dominant"
            break;
        }
        case CQ_MAJ7:
            if (!keyIsMinor(key) && (rel == 3 || rel == 8 || rel == 10))
                score += 3; // borrowed from the minor: bIII bVI bVII
            if (role == 0 || role == 1)
                score += 1; // the melody on the root or 3rd: plainly that chord
            if (!sevenths && role == 3)
                score -= 2; // a triad would leave the melody off the chord
            break;
        case CQ_MIN7:
            if (!keyIsMinor(key) && (rel == 5 || rel == 7))
                score += 2; // borrowed iv, v
            if (!sevenths && role == 3)
                score -= 2;
            break;
        case CQ_M7B5:
            // The ii of a minor ii-V: a fifth above a dominant that resolves
            // to a chord of the key.
            if (degreeOf(scale, (uint8_t)((r + 10 + 12 - tonic) % 12)) >= 0)
                score += 2;
            break;
        case CQ_DIM7:
            if (role == 0)
                score += 1; // named for the moving melody note (the four share their notes)
            if (rel == 11)
                score += 5; // the leading-tone vii-o7
            else if (degreeOf(scale, (uint8_t)((rel + 1) % 12)) >= 0 && keyChordQuality(key, (uint8_t)((r + 1) % 12), 1) != CQ_M7B5)
                score += 3; // passing: a half step under a chord of the key
            break;
        default:
            break;
        }
        if (from >= 0 && deg >= 0)
            score += PROGRESSION[from][deg];
        if (score > bestScore) {
            bestScore = score;
            best = r;
        }
    }
    if (best < 0) { // cannot happen (every quality has a root under any note); be safe
        best = melodyPc;
    }
    *rootPc = (uint8_t)best;
    *quality = want;
    if (!h->valid || h->rootPc != *rootPc || h->quality != (uint8_t)want)
        h->passed = 0;
    h->valid = 1;
    h->rootPc = *rootPc;
    h->quality = (uint8_t)want;
}

void harmonizerResolve(Harmonizer *h, uint8_t key, uint8_t melodyPc, bool sevenths, uint8_t *rootPc,
                       ChordQuality *quality) {
    h->passing = 1; // as if after a passing note: this one cannot pass
    harmonizerChoose(h, key, melodyPc, sevenths, false, rootPc, quality);
}

void harmonizerChoose(Harmonizer *h, uint8_t key, uint8_t melodyPc, bool sevenths, bool phraseStart,
                      uint8_t *rootPc, ChordQuality *quality) {
    key %= KEY_ALL_COUNT;
    melodyPc %= 12;
    const uint8_t prevMelody = h->lastMelody;
    const bool prevPassing = h->passing != 0;
    h->lastMelody = melodyPc;
    h->passing = 0;
    // The quality the current chord would have now (VOICING may have changed).
    if (h->valid && !phraseStart) {
        const ChordQuality cur = (ChordQuality)h->quality;
        if (harmonizerFits(key, h->rootPc, cur, melodyPc)) {
            *rootPc = h->rootPc;
            *quality = cur;
            return;
        }
        // A passing note: in the scale, a step from a melody note that was a
        // chord tone, over one of the key's own chords (a secondary dominant
        // must resolve), and not an "avoid note" - a half step above a chord
        // tone, which grinds against it (F over C, C over G7): those change
        // the chord at once. The chord holds; the voicer keeps the other
        // voices still.
        if (prevMelody < 12 && !prevPassing && !h->passed) {
            const uint8_t *scale = SCALE[keyIsMinor(key) ? 1 : 0];
            const uint8_t d = (uint8_t)((melodyPc + 12 - prevMelody) % 12);
            const bool step = d == 1 || d == 2 || d == 10 || d == 11;
            const bool inScale = degreeOf(scale, (uint8_t)((melodyPc + 12 - key % 12) % 12)) >= 0 &&
                                 degreeOf(scale, (uint8_t)((prevMelody + 12 - key % 12) % 12)) >= 0;
            const bool keyChord = degreeOf(scale, (uint8_t)((h->rootPc + 12 - key % 12) % 12)) >= 0 &&
                                  (cur == keyChordQuality(key, h->rootPc, 0) ||
                                   cur == keyChordQuality(key, h->rootPc, 1));
            bool avoid = false;
            int8_t iv[4];
            const uint8_t tn = chordQualityTones(cur, iv);
            for (uint8_t i = 0; i < tn; i++)
                avoid |= (uint8_t)((h->rootPc + iv[i] + 1) % 12) == melodyPc;
            if (step && inScale && keyChord && !avoid) {
                *rootPc = h->rootPc;
                *quality = cur;
                h->passing = 1;
                h->passed = 1;
                return;
            }
        }
    }
    if (keyIsBlues(key))
        chooseBlues(h, key, melodyPc, phraseStart, rootPc, quality);
    else
        chooseTonal(h, key, melodyPc, sevenths, phraseStart, rootPc, quality);
    if (!h->valid || h->rootPc != *rootPc || h->quality != (uint8_t)*quality)
        h->passed = 0; // a new chord: it may have its passing note
    h->valid = 1;
    h->rootPc = *rootPc;
    h->quality = (uint8_t)*quality;
}
