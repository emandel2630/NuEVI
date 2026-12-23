#include "keytracker.h"

#include <math.h>

// ------------------------------------------------------------------ tuning
//
// Salience units are "seconds of sounding", plus a fixed amount per onset so
// short notes still count. Durations are capped so one long held note cannot
// outvote a phrase.
#define TAU_MS 10000.0f       // histogram leak time constant
#define ONSET_WEIGHT 0.3f     // per note start
#define HOLD_CAP_MS 2000u     // longest duration a single note is credited for
#define MIN_EVIDENCE 1.5f     // total salience before listening may decide anything
#define MIN_DISTINCT_PCS 3    // distinct pitch classes needed for the first decision (I-IV-V is 3)
#define SWITCH_MARGIN 0.10f   // a new key must beat the current one by this much...
#define SWITCH_MIN_R 0.50f    // ...correlate at least this well...
#define SWITCH_PERSIST 2      // ...and keep winning for this many notes in a row
#define SEED_MASS 4.0f        // histogram mass a declared/menu key is worth (~5 notes)

// Arpeggio declaration.
#define ARP_IOI_MS 400u   // max time between successive arpeggio notes
#define ARP_REST_MS 250u  // silence that makes the first note a phrase start
#define ARP_MAX_SPAN 24   // semitones, lowest to highest note
#define ARP_GLITCH_MS 45u // an onset replaced this soon was a passing fingering

// PROFILE[source][minor][semitones above tonic].
static const float PROFILE[2][2][12] = {
    {
        // Melody: Temperley's key profiles (Kostka-Payne corpus).
        {0.748f, 0.060f, 0.488f, 0.082f, 0.670f, 0.460f, 0.096f, 0.715f, 0.104f, 0.366f, 0.057f, 0.400f},
        {0.712f, 0.084f, 0.474f, 0.618f, 0.049f, 0.460f, 0.105f, 0.747f, 0.404f, 0.067f, 0.133f, 0.330f},
    },
    {
        // Chord roots: how often each degree carries a chord. Shaped on corpus
        // root counts (I, V, IV dominate; ii and vi next; bVII the commonest
        // borrowed root) with ii and V raised for jazz ii-V practice.
        //   I    bII   ii   bIII  iii   IV   #iv   V    bVI   vi   bVII  vii
        {1.00f, 0.10f, 0.60f, 0.15f, 0.25f, 0.60f, 0.08f, 0.80f, 0.15f, 0.45f, 0.20f, 0.08f},
        //   i    bII   ii   III  #iii  iv   #iv   V    VI   #vi   VII  vii
        {1.00f, 0.10f, 0.40f, 0.35f, 0.05f, 0.55f, 0.05f, 0.80f, 0.40f, 0.05f, 0.30f, 0.10f},
    },
};

static const char *const KEY_NAMES[KEY_COUNT] = {
    "C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B",
    "Cm", "C#m", "Dm", "Ebm", "Em", "Fm", "F#m", "Gm", "G#m", "Am", "Bbm", "Bm",
};

// Chord quality per scale degree (semitones above the tonic).
static const ChordQuality DIATONIC[2][2][12] = {
    {
        // major, triads: I bII ii bIII iii IV #iv V bVI vi bVII vii
        {CQ_MAJ, CQ_MAJ, CQ_MIN, CQ_MAJ, CQ_MIN, CQ_MAJ, CQ_DIM, CQ_DOM7, CQ_MAJ, CQ_MIN, CQ_MAJ, CQ_DIM},
        // major, sevenths
        {CQ_MAJ7, CQ_DOM7, CQ_MIN7, CQ_MAJ7, CQ_MIN7, CQ_MAJ7, CQ_M7B5, CQ_DOM7, CQ_MAJ7, CQ_MIN7, CQ_DOM7, CQ_M7B5},
    },
    {
        // minor, triads: i bII ii III #iii iv #iv V VI #vi VII vii
        {CQ_MIN, CQ_MAJ, CQ_DIM, CQ_MAJ, CQ_DIM, CQ_MIN, CQ_DIM, CQ_DOM7, CQ_MAJ, CQ_DIM, CQ_MAJ, CQ_DIM},
        // minor, sevenths
        {CQ_MIN7, CQ_MAJ7, CQ_M7B5, CQ_MAJ7, CQ_DIM7, CQ_MIN7, CQ_M7B5, CQ_DOM7, CQ_MAJ7, CQ_M7B5, CQ_DOM7, CQ_DIM7},
    },
};

// Blues keys, by root relative to the tonic. [0] blues, [1] minor blues.
static const ChordQuality BLUES[2][12] = {
    // I7 bII7 ii7 bIII7 iii7 IV7 #ivo7 V7 bVI7 VI7 bVII7 viio7
    {CQ_DOM7, CQ_DOM7, CQ_MIN7, CQ_DOM7, CQ_MIN7, CQ_DOM7, CQ_DIM7, CQ_DOM7, CQ_DOM7, CQ_DOM7, CQ_DOM7, CQ_DIM7},
    // i7 bII7 iiø bIIImaj7 iiio7 iv7 #ivo7 V7 bVI7 viø bVII7 viio7
    {CQ_MIN7, CQ_DOM7, CQ_M7B5, CQ_MAJ7, CQ_DIM7, CQ_MIN7, CQ_DIM7, CQ_DOM7, CQ_DOM7, CQ_M7B5, CQ_DOM7, CQ_DIM7},
};

// Chords an arpeggio can declare, as pitch-class sets relative to the root.
struct ArpShape {
    uint8_t n;
    uint8_t iv[4];
    uint8_t minor;
};
static const ArpShape ARP_SHAPES[] = {
    {3, {0, 4, 7, 0}, 0},  // major
    {3, {0, 3, 7, 0}, 1},  // minor
    {4, {0, 4, 7, 11}, 0}, // maj7
    {4, {0, 4, 7, 10}, 0}, // dom7 - the key of its root (blues/mixolydian reading)
    {4, {0, 3, 7, 10}, 1}, // min7
};

// ------------------------------------------------------------------ helpers

static void decayTo(KeyTracker *k, uint32_t nowMs) {
    uint32_t dt = nowMs - k->lastDecayMs;
    if (dt == 0)
        return;
    float f = expf(-(float)dt / TAU_MS);
    for (uint8_t s = 0; s < 2; s++)
        for (uint8_t i = 0; i < 12; i++)
            k->salience[s][i] *= f;
    k->lastDecayMs = nowMs;
}

// Credit the note that was sounding with its duration. Decay first, so the
// note is not also decayed over the time it was being held.
static void closeHeld(KeyTracker *k, uint32_t nowMs) {
    if (k->heldPc < 0)
        return;
    uint32_t d = nowMs - k->heldSinceMs;
    if (d > HOLD_CAP_MS)
        d = HOLD_CAP_MS;
    k->salience[k->heldSrc][k->heldPc] += (float)d / 1000.0f;
    k->heldPc = -1;
}

// Replace both histograms with the key's own profiles, SEED_MASS in total.
static void seed(KeyTracker *k, uint8_t key) {
    const uint8_t minor = key >= KEY_MINOR ? 1 : 0;
    const uint8_t tonic = key % 12;
    for (uint8_t s = 0; s < 2; s++) {
        const float *p = PROFILE[s][minor];
        float sum = 0.0f;
        for (uint8_t i = 0; i < 12; i++)
            sum += p[i];
        for (uint8_t pc = 0; pc < 12; pc++)
            k->salience[s][pc] = 0.5f * SEED_MASS * p[(pc + 12 - tonic) % 12] / sum;
    }
    k->key = key;
    k->established = 1;
    k->challenger = -1;
    k->challengerCount = 0;
}

// Pearson r against a profile only needs the profile centred and its norm,
// and the histogram's own spread; the rest is one 12-term dot product per key.
// Computed once, so a full 24-key evaluation is ~600 multiply-adds - this runs
// in soft float on a Teensy 3.2.
static float s_centred[2][2][12]; // PROFILE minus its mean
static float s_norm[2][2];        // sqrt(sum of squares) of the above
static bool s_prepared = false;

static void prepareProfiles() {
    if (s_prepared)
        return;
    for (uint8_t s = 0; s < 2; s++) {
        for (uint8_t m = 0; m < 2; m++) {
            float mean = 0.0f;
            for (uint8_t i = 0; i < 12; i++)
                mean += PROFILE[s][m][i];
            mean /= 12.0f;
            float ss = 0.0f;
            for (uint8_t i = 0; i < 12; i++) {
                s_centred[s][m][i] = PROFILE[s][m][i] - mean;
                ss += s_centred[s][m][i] * s_centred[s][m][i];
            }
            s_norm[s][m] = sqrtf(ss);
        }
    }
    s_prepared = true;
}

// Mass and spread (sqrt of the centred sum of squares) of one histogram.
static void histStats(const float *x, float *massOut, float *spreadOut) {
    float m = 0.0f;
    for (uint8_t i = 0; i < 12; i++)
        m += x[i];
    const float mean = m / 12.0f;
    float ss = 0.0f;
    for (uint8_t i = 0; i < 12; i++)
        ss += (x[i] - mean) * (x[i] - mean);
    *massOut = m;
    *spreadOut = sqrtf(ss);
}

// The centred profile sums to zero, so the histogram need not be centred.
static float pearson(const float *x, float spread, uint8_t src, uint8_t minor, uint8_t tonic) {
    if (spread <= 0.0f)
        return 0.0f;
    const float *c = s_centred[src][minor];
    float sxy = 0.0f;
    for (uint8_t pc = 0; pc < 12; pc++)
        sxy += x[pc] * c[(pc + 12 - tonic) % 12];
    return sxy / (spread * s_norm[src][minor]);
}

// All 24 keys at once, sharing the histogram statistics.
static void scoreKeys(const KeyTracker *k, float *r) {
    prepareProfiles();
    float m[2], spread[2];
    for (uint8_t s = 0; s < 2; s++)
        histStats(k->salience[s], &m[s], &spread[s]);
    const float den = m[0] + m[1];
    for (uint8_t key = 0; key < KEY_COUNT; key++) {
        const uint8_t minor = key >= KEY_MINOR ? 1 : 0;
        const uint8_t tonic = key % 12;
        float num = 0.0f;
        for (uint8_t s = 0; s < 2; s++)
            if (m[s] > 0.0f)
                num += m[s] * pearson(k->salience[s], spread[s], s, minor, tonic);
        r[key] = den > 0.0f ? num / den : 0.0f;
    }
}

float keyTrackerCorrelation(const KeyTracker *k, uint8_t key) {
    float r[KEY_COUNT];
    scoreKeys(k, r);
    return r[key % KEY_COUNT];
}

// Does this pitch-class set (bitmask) spell one of ARP_SHAPES, in any inversion?
static bool matchShape(uint16_t pcs, uint8_t distinct, uint8_t *tonic, uint8_t *minor) {
    for (uint8_t s = 0; s < sizeof(ARP_SHAPES) / sizeof(ARP_SHAPES[0]); s++) {
        const ArpShape *sh = &ARP_SHAPES[s];
        if (sh->n != distinct)
            continue;
        for (uint8_t root = 0; root < 12; root++) {
            uint16_t want = 0;
            for (uint8_t i = 0; i < sh->n; i++)
                want |= (uint16_t)(1u << ((root + sh->iv[i]) % 12));
            if (want == pcs) {
                *tonic = root;
                *minor = sh->minor;
                return true;
            }
        }
    }
    return false;
}

// Look for a declaration ending on the newest onset: the last 3 or 4 notes,
// starting from a rest, quick, one direction, spelling a triad or seventh.
static bool detectArpeggio(const KeyTracker *k, uint8_t *key) {
    for (uint8_t len = 3; len <= KEY_ARP_MAX; len++) {
        if (k->arpCount < len)
            break;
        const uint8_t first = (uint8_t)(k->arpCount - len);
        if (!k->arpPhraseStart[first])
            continue;

        bool ok = true;
        int dir = 0;
        uint16_t pcs = 0;
        uint8_t lo = 127, hi = 0;
        for (uint8_t i = first; i < k->arpCount && ok; i++) {
            const uint8_t n = k->arpNote[i];
            pcs |= (uint16_t)(1u << (n % 12));
            if (n < lo)
                lo = n;
            if (n > hi)
                hi = n;
            if (i == first)
                continue;
            if (k->arpMs[i] - k->arpMs[i - 1] > ARP_IOI_MS)
                ok = false;
            const int d = (n > k->arpNote[i - 1]) ? 1 : (n < k->arpNote[i - 1]) ? -1 : 0;
            if (d == 0 || (dir != 0 && d != dir))
                ok = false;
            dir = d;
        }
        if (!ok || hi - lo > ARP_MAX_SPAN)
            continue;

        uint8_t distinct = 0;
        for (uint8_t pc = 0; pc < 12; pc++)
            if (pcs & (1u << pc))
                distinct++;
        uint8_t tonic, minor;
        if (matchShape(pcs, distinct, &tonic, &minor)) {
            *key = (uint8_t)(tonic + (minor ? KEY_MINOR : 0));
            return true;
        }
    }
    return false;
}

static KeyChange listen(KeyTracker *k) {
    // Both sources pooled, for the evidence thresholds only.
    float pooled[12];
    float total = 0.0f, peak = 0.0f;
    for (uint8_t i = 0; i < 12; i++) {
        pooled[i] = k->salience[KEY_SRC_MELODY][i] + k->salience[KEY_SRC_ROOT][i];
        total += pooled[i];
        if (pooled[i] > peak)
            peak = pooled[i];
    }
    if (total < MIN_EVIDENCE)
        return KEY_CHANGE_NONE;

    float r[KEY_COUNT];
    scoreKeys(k, r);
    uint8_t best = 0;
    for (uint8_t key = 1; key < KEY_COUNT; key++)
        if (r[key] > r[best])
            best = key;

    if (!k->established) {
        // First decision: no incumbent to defend, just enough evidence.
        uint8_t distinct = 0;
        for (uint8_t i = 0; i < 12; i++)
            if (pooled[i] > 0.05f * peak)
                distinct++;
        if (distinct < MIN_DISTINCT_PCS)
            return KEY_CHANGE_NONE;
        const bool changed = (best != k->key);
        k->key = best;
        k->established = 1;
        return changed ? KEY_CHANGE_AUTO : KEY_CHANGE_NONE;
    }

    if (best == k->key || r[best] < SWITCH_MIN_R || r[best] - r[k->key] < SWITCH_MARGIN) {
        k->challenger = -1;
        k->challengerCount = 0;
        return KEY_CHANGE_NONE;
    }
    if (k->challenger == (int8_t)best) {
        k->challengerCount++;
    } else {
        k->challenger = (int8_t)best;
        k->challengerCount = 1;
    }
    if (k->challengerCount < SWITCH_PERSIST)
        return KEY_CHANGE_NONE;
    k->key = best;
    k->challenger = -1;
    k->challengerCount = 0;
    return KEY_CHANGE_AUTO;
}

// ------------------------------------------------------------------ API

void keyTrackerInit(KeyTracker *k, uint8_t key, uint8_t follow) {
    for (uint8_t s = 0; s < 2; s++)
        for (uint8_t i = 0; i < 12; i++)
            k->salience[s][i] = 0.0f;
    k->lastDecayMs = 0;
    k->lastOffMs = 0;
    k->heldSinceMs = 0;
    k->heldPc = -1;
    k->heldSrc = KEY_SRC_MELODY;
    k->key = (uint8_t)(key % KEY_COUNT);
    k->established = 0;
    k->follow = follow;
    k->everPlayed = 0;
    k->challenger = -1;
    k->challengerCount = 0;
    k->arpCount = 0;
}

KeyChange keyTrackerNoteOn(KeyTracker *k, uint8_t note, uint32_t nowMs, bool isRoot) {
    const bool phraseStart = (k->heldPc < 0) && (!k->everPlayed || (nowMs - k->lastOffMs) >= ARP_REST_MS);
    if (!k->everPlayed)
        k->lastDecayMs = nowMs;

    decayTo(k, nowMs);
    closeHeld(k, nowMs);

    const uint8_t pc = note % 12;
    const uint8_t src = isRoot ? KEY_SRC_ROOT : KEY_SRC_MELODY;
    k->salience[src][pc] += ONSET_WEIGHT;
    k->heldPc = (int8_t)pc;
    k->heldSrc = src;
    k->heldSinceMs = nowMs;
    k->everPlayed = 1;

    // A phrase start begins a new candidate arpeggio; otherwise append,
    // dropping the oldest onset when full. An onset followed this quickly by
    // another was a passing fingering on the way between two valve
    // combinations (a slurred arpeggio crosses several): replace it, keeping
    // its phrase-start mark, so it cannot spoil the arpeggio.
    bool startsPhrase = phraseStart;
    if (phraseStart)
        k->arpCount = 0;
    else if (k->arpCount && (nowMs - k->arpMs[k->arpCount - 1]) < ARP_GLITCH_MS)
        startsPhrase = k->arpPhraseStart[--k->arpCount] != 0;
    if (k->arpCount == KEY_ARP_MAX) {
        for (uint8_t i = 1; i < KEY_ARP_MAX; i++) {
            k->arpNote[i - 1] = k->arpNote[i];
            k->arpMs[i - 1] = k->arpMs[i];
            k->arpPhraseStart[i - 1] = k->arpPhraseStart[i];
        }
        k->arpCount--;
    }
    k->arpNote[k->arpCount] = note;
    k->arpMs[k->arpCount] = nowMs;
    k->arpPhraseStart[k->arpCount] = startsPhrase ? 1 : 0;
    k->arpCount++;

    uint8_t declared;
    if (detectArpeggio(k, &declared)) {
        seed(k, declared);
        k->arpCount = 0; // one declaration per gesture
        return KEY_CHANGE_ARP;
    }

    if (k->follow == KEY_FOLLOW_AUTO)
        return listen(k);
    return KEY_CHANGE_NONE;
}

void keyTrackerNoteOff(KeyTracker *k, uint32_t nowMs) {
    if (k->heldPc < 0)
        return;
    decayTo(k, nowMs);
    closeHeld(k, nowMs);
    k->lastOffMs = nowMs;
}

void keyTrackerSetKey(KeyTracker *k, uint8_t key) {
    seed(k, (uint8_t)(key % KEY_COUNT));
}

ChordQuality keyChordQuality(uint8_t key, uint8_t rootPc, uint8_t sevenths) {
    key %= KEY_ALL_COUNT;
    const uint8_t degree = (uint8_t)((rootPc % 12 + 12 - key % 12) % 12);
    if (keyIsBlues(key))
        return BLUES[keyIsMinor(key) ? 1 : 0][degree];
    return DIATONIC[keyIsMinor(key) ? 1 : 0][sevenths ? 1 : 0][degree];
}

const char *keyName(uint8_t key) {
    return KEY_NAMES[key % KEY_COUNT];
}
