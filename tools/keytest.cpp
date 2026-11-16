// Host harness for diatonic key mode: keytracker.cpp plus chordvoicer.cpp's
// anchored voicing. No Arduino, no Teensy.
//   make -C tools keytest && ./tools/keytest

#include <stdio.h>
#include <string.h>

#include "../NuEVI/chordvoicer.h"
#include "../NuEVI/keytracker.h"

static int g_failures = 0;

static void fail(const char *what, const char *detail) {
    g_failures++;
    printf("  FAIL %s: %s\n", what, detail);
}

static void expectKey(const KeyTracker *k, uint8_t want, const char *what) {
    char d[64];
    if (k->key != want) {
        snprintf(d, sizeof d, "got %s, want %s", keyName(k->key), keyName(want));
        fail(what, d);
    } else {
        printf("  ok   %-52s -> %s\n", what, keyName(k->key));
    }
}

// Play notes: MIDI note, duration ms, gap after (ms). gap 0 = legato into the next.
struct Ev {
    uint8_t note;
    uint16_t dur;
    uint16_t gap;
};

static uint32_t play(KeyTracker *k, uint32_t t, const Ev *ev, int n, KeyChange *lastChange = 0,
                     bool roots = false) {
    for (int i = 0; i < n; i++) {
        KeyChange c = keyTrackerNoteOn(k, ev[i].note, t, roots);
        if (lastChange && c != KEY_CHANGE_NONE)
            *lastChange = c;
        t += ev[i].dur;
        if (ev[i].gap) {
            keyTrackerNoteOff(k, t);
            t += ev[i].gap;
        }
    }
    return t;
}

// Repeat a phrase to fill roughly `ms` of playing.
static uint32_t playFor(KeyTracker *k, uint32_t t, const Ev *ev, int n, uint32_t ms, bool roots = false) {
    const uint32_t end = t + ms;
    while (t < end)
        t = play(k, t, ev, n, 0, roots);
    return t;
}

#define N(a) (int)(sizeof(a) / sizeof((a)[0]))

// ------------------------------------------------------------------ melodies

// Twinkle-ish line in C major, quarter notes at 120.
static const Ev C_MAJOR_TUNE[] = {
    {60, 450, 50}, {60, 450, 50}, {67, 450, 50}, {67, 450, 50}, {69, 450, 50}, {69, 450, 50},
    {67, 900, 100}, {65, 450, 50}, {65, 450, 50}, {64, 450, 50}, {64, 450, 50}, {62, 450, 50},
    {62, 450, 50}, {60, 900, 300},
};

// A harmonic-minor line: A B C D E F G# A, landing on A and E.
static const Ev A_MINOR_TUNE[] = {
    {69, 600, 0}, {71, 300, 0}, {72, 600, 0}, {74, 300, 0}, {76, 900, 100}, {77, 300, 0},
    {68, 300, 0}, {69, 900, 200}, {64, 450, 0}, {72, 450, 0}, {71, 450, 0}, {69, 900, 300},
};

// G major material with F# and the G-B-D outline, no arpeggio gesture.
static const Ev G_MAJOR_TUNE[] = {
    {67, 450, 0}, {69, 450, 0}, {71, 450, 0}, {72, 450, 0}, {74, 900, 50}, {78, 450, 0},
    {79, 900, 100}, {74, 450, 0}, {71, 450, 0}, {69, 450, 0}, {66, 450, 0}, {67, 900, 300},
};

// Comping roots (chords armed), half notes, tonic held a whole note.
// Bb major ii-V-I-IV: C F Bb Eb - no D anywhere, so no third of the key.
static const Ev BB_ROOTS[] = {
    {48, 900, 100}, {53, 900, 100}, {58, 1900, 100}, {51, 900, 100}, {48, 900, 100},
    {53, 900, 100}, {46, 1900, 300},
};
// F major I-vi-ii-V: F D G C.
static const Ev F_ROOTS[] = {{53, 1900, 100}, {50, 900, 100}, {55, 900, 100}, {48, 900, 300}};
// C major pop I-V-vi-IV: C G A F.
static const Ev C_POP_ROOTS[] = {{48, 1900, 100}, {55, 900, 100}, {57, 900, 100}, {53, 900, 300}};
// D minor i-iv-V-i: D G A D.
static const Ev DM_ROOTS[] = {{50, 1900, 100}, {55, 900, 100}, {57, 900, 100}, {50, 1900, 300}};

static void testListening() {
    printf("Listening\n");
    KeyTracker k;

    keyTrackerInit(&k, 7, KEY_FOLLOW_AUTO); // start wrong on purpose
    play(&k, 1000, C_MAJOR_TUNE, N(C_MAJOR_TUNE));
    expectKey(&k, 0, "C major tune, from G");

    keyTrackerInit(&k, 0, KEY_FOLLOW_AUTO);
    play(&k, 1000, A_MINOR_TUNE, N(A_MINOR_TUNE));
    expectKey(&k, 9 + KEY_MINOR, "A harmonic minor tune");

    keyTrackerInit(&k, 0, KEY_FOLLOW_AUTO);
    playFor(&k, 1000, BB_ROOTS, N(BB_ROOTS), 15000, true);
    expectKey(&k, 10, "Bb comping roots ii-V-I-IV");

    keyTrackerInit(&k, 0, KEY_FOLLOW_AUTO);
    playFor(&k, 1000, F_ROOTS, N(F_ROOTS), 15000, true);
    expectKey(&k, 5, "F comping roots I-vi-ii-V");

    keyTrackerInit(&k, 7, KEY_FOLLOW_AUTO);
    playFor(&k, 1000, C_POP_ROOTS, N(C_POP_ROOTS), 15000, true);
    expectKey(&k, 0, "C comping roots I-V-vi-IV, from G");

    // i-iv-V has the same roots as I-IV-V: roots alone find the tonic, not
    // the mode. That takes melody or a declaration.
    keyTrackerInit(&k, 0, KEY_FOLLOW_AUTO);
    playFor(&k, 1000, DM_ROOTS, N(DM_ROOTS), 15000, true);
    if (k.key % 12 != 2)
        fail("D i-iv-V roots find tonic D", keyName(k.key));
    else
        printf("  ok   %-52s -> %s (mode needs melody)\n", "D i-iv-V roots find tonic D", keyName(k.key));

    keyTrackerInit(&k, 0, KEY_FOLLOW_AUTO);
    const Ev dmArp[] = {{62, 150, 0}, {65, 150, 0}, {69, 500, 400}};
    uint32_t td = play(&k, 1000, dmArp, N(dmArp));
    playFor(&k, td, DM_ROOTS, N(DM_ROOTS), 20000, true);
    expectKey(&k, 2 + KEY_MINOR, "Dm arpeggio, then 20 s of i-iv-V-i roots");

    // Melody, then comping in the same key: switching source must not move it.
    keyTrackerInit(&k, 0, KEY_FOLLOW_AUTO);
    uint32_t tm = playFor(&k, 1000, C_MAJOR_TUNE, N(C_MAJOR_TUNE), 10000);
    playFor(&k, tm, C_POP_ROOTS, N(C_POP_ROOTS), 15000, true);
    expectKey(&k, 0, "C melody, then C I-V-vi-IV comping");

    // Hysteresis: established in C, a short chromatic flurry must not move it.
    keyTrackerInit(&k, 0, KEY_FOLLOW_AUTO);
    uint32_t t = playFor(&k, 1000, C_MAJOR_TUNE, N(C_MAJOR_TUNE), 12000);
    const Ev chromatic[] = {{66, 200, 0}, {68, 200, 0}, {70, 200, 0}, {61, 200, 50}};
    KeyChange c = KEY_CHANGE_NONE;
    t = play(&k, t, chromatic, N(chromatic), &c);
    expectKey(&k, 0, "C held through F# G# Bb C# passing notes");

    // Modulation: sustained G major material does move it.
    uint32_t moved = 0;
    const uint32_t start = t;
    while (t < start + 30000 && !moved) {
        t = play(&k, t, G_MAJOR_TUNE, N(G_MAJOR_TUNE));
        if (k.key == 7)
            moved = t - start;
    }
    expectKey(&k, 7, "modulates C -> G on sustained G material");
    printf("       (took %.1f s of G major playing)\n", moved / 1000.0);

    // ARP-only follow ignores melody.
    keyTrackerInit(&k, 0, KEY_FOLLOW_ARP);
    playFor(&k, 1000, G_MAJOR_TUNE, N(G_MAJOR_TUNE), 20000);
    expectKey(&k, 0, "ARP follow ignores 20 s of G major melody");
}

static void testArpeggio() {
    printf("Arpeggio declaration\n");
    KeyTracker k;
    KeyChange c;

    struct Case {
        const char *what;
        Ev ev[6];
        int n;
        int want; // key, or -1 for "no declaration"
    };
    const Case cases[] = {
        {"F A C up, from rest", {{65, 200, 0}, {69, 200, 0}, {72, 400, 300}}, 3, 5},
        {"D F A up (minor)", {{62, 200, 0}, {65, 200, 0}, {69, 400, 300}}, 3, 2 + KEY_MINOR},
        {"G E C down", {{79, 150, 0}, {76, 150, 0}, {72, 400, 300}}, 3, 0},
        {"E G C up (1st inversion C)", {{64, 200, 0}, {67, 200, 0}, {72, 400, 300}}, 3, 0},
        {"Bb D F Ab, tongued (Bb7)", {{58, 150, 40}, {62, 150, 40}, {65, 150, 40}, {68, 400, 300}}, 4, 10},
        {"C Eb G Bb (Cm7)", {{60, 150, 0}, {63, 150, 0}, {67, 150, 0}, {70, 400, 300}}, 4, 0 + KEY_MINOR},
        {"slow: F A C at 600 ms", {{65, 600, 0}, {69, 600, 0}, {72, 400, 300}}, 3, -1},
        {"not one direction: F C A", {{65, 200, 0}, {72, 200, 0}, {69, 400, 300}}, 3, -1},
        {"not a chord: C D E", {{60, 200, 0}, {62, 200, 0}, {64, 400, 300}}, 3, -1},
        {"diminished: B D F", {{59, 200, 0}, {62, 200, 0}, {65, 400, 300}}, 3, -1},
        // Slurring between valve combinations can sound a passing fingering for
        // a few ms; those must not spoil the arpeggio.
        {"G (A) B (C) D slurred, passing fingerings", {{55, 200, 0}, {57, 20, 0}, {59, 200, 0}, {60, 15, 0}, {62, 400, 300}}, 5, 7},
        {"(E) G B D, passing fingering first", {{52, 25, 0}, {55, 200, 0}, {59, 200, 0}, {62, 400, 300}}, 4, 7},
    };
    for (const Case &cs : cases) {
        keyTrackerInit(&k, 11 + KEY_MINOR, KEY_FOLLOW_ARP); // Bm: matches nothing above
        c = KEY_CHANGE_NONE;
        play(&k, 5000, cs.ev, cs.n, &c);
        char d[96];
        if (cs.want < 0) {
            if (c == KEY_CHANGE_ARP) {
                snprintf(d, sizeof d, "declared %s, want nothing", keyName(k.key));
                fail(cs.what, d);
            } else {
                printf("  ok   %-52s -> ignored\n", cs.what);
            }
        } else if (c != KEY_CHANGE_ARP) {
            fail(cs.what, "not recognised");
        } else {
            expectKey(&k, (uint8_t)cs.want, cs.what);
        }
    }

    // Mid-phrase: the same F A C, but legato out of a running line.
    keyTrackerInit(&k, 0, KEY_FOLLOW_ARP);
    const Ev midPhrase[] = {{62, 200, 0}, {64, 200, 0}, {65, 200, 0}, {69, 200, 0}, {72, 400, 300}};
    c = KEY_CHANGE_NONE;
    play(&k, 5000, midPhrase, N(midPhrase), &c);
    if (c == KEY_CHANGE_ARP)
        fail("F A C inside a running line", "declared");
    else
        printf("  ok   %-52s -> ignored\n", "F A C inside a running line");

    // A declaration sticks: AUTO listening must not undo it on a few notes.
    keyTrackerInit(&k, 0, KEY_FOLLOW_AUTO);
    uint32_t t = playFor(&k, 1000, C_MAJOR_TUNE, N(C_MAJOR_TUNE), 15000);
    const Ev ebArp[] = {{63, 150, 0}, {67, 150, 0}, {70, 500, 400}};
    t = play(&k, t, ebArp, N(ebArp));
    const Ev ebLine[] = {{70, 400, 0}, {68, 400, 0}, {67, 400, 0}, {65, 400, 0}, {63, 800, 300}};
    play(&k, t, ebLine, N(ebLine));
    expectKey(&k, 3, "Eb arpeggio after 15 s of C, then an Eb line");
}

static void testDiatonic() {
    printf("Diatonic chords\n");
    static const char *Q[CQ_ALL_COUNT] = {"dim7", "m7b5", "m7", "7", "maj7", "7sus4", "", "m", "dim", "sus4"};
    static const char *PC[12] = {"C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
    struct Row {
        const char *what;
        uint8_t key;
        uint8_t sevenths;
        const char *want;
    };
    const Row rows[] = {
        {"C major triads", 0, 0, "C Dm Em F G7 Am Bdim"},
        {"C major sevenths", 0, 1, "Cmaj7 Dm7 Em7 Fmaj7 G7 Am7 Bm7b5"},
        {"A minor triads", 9 + KEY_MINOR, 0, "Am Bdim C Dm E7 F G"},
        {"A minor sevenths", 9 + KEY_MINOR, 1, "Am7 Bm7b5 Cmaj7 Dm7 E7 Fmaj7 G7"},
        {"Bb major triads", 10, 0, "Bb Cm Dm Eb F7 Gm Adim"},
    };
    const uint8_t majorSteps[7] = {0, 2, 4, 5, 7, 9, 11};
    const uint8_t minorSteps[7] = {0, 2, 3, 5, 7, 8, 10};
    for (const Row &r : rows) {
        char got[96] = "";
        const uint8_t *steps = (r.key >= KEY_MINOR) ? minorSteps : majorSteps;
        for (int i = 0; i < 7; i++) {
            const uint8_t pc = (uint8_t)((r.key % 12 + steps[i]) % 12);
            char one[16];
            snprintf(one, sizeof one, "%s%s%s", i ? " " : "", PC[pc], Q[keyChordQuality(r.key, pc, r.sevenths)]);
            strncat(got, one, sizeof got - strlen(got) - 1);
        }
        if (strcmp(got, r.want) != 0) {
            char d[200];
            snprintf(d, sizeof d, "got \"%s\", want \"%s\"", got, r.want);
            fail(r.what, d);
        } else {
            printf("  ok   %-20s %s\n", r.what, got);
        }
    }
}

// ------------------------------------------------------------------ voicing

static const int8_t TONES[CQ_ALL_COUNT][4] = {
    {0, 3, 6, 9}, {0, 3, 6, 10}, {0, 3, 7, 10}, {0, 4, 7, 10}, {0, 4, 7, 11},
    {0, 5, 7, 10}, {0, 4, 7, -1}, {0, 3, 7, -1}, {0, 3, 6, -1}, {0, 5, 7, -1},
};

static void formatV(const ChordVoicing *v, char *out, size_t n) {
    static const char *PC[12] = {"C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
    out[0] = 0;
    for (uint8_t i = 0; i < v->count; i++) {
        char one[12];
        snprintf(one, sizeof one, "%s%s%d", i ? " " : "", PC[v->notes[i] % 12], v->notes[i] / 12 - 1);
        strncat(out, one, n - strlen(out) - 1);
    }
}

// Every chord tone exactly once, close position, ascending, in the window,
// bass (if any) is the root an octave below the anchor.
static void checkAnchored(const ChordVoicing *v, uint8_t anchor, ChordQuality q, bool bass, const char *what) {
    char d[160], f[64];
    formatV(v, f, sizeof f);
    uint8_t n = 0;
    while (n < 4 && TONES[q][n] >= 0)
        n++;
    if (v->count != n + (bass ? 1 : 0) || v->bassCount != (bass ? 1 : 0)) {
        snprintf(d, sizeof d, "%s: voice count %d", f, v->count);
        fail(what, d);
        return;
    }
    if (bass && v->notes[0] != anchor - 12) {
        snprintf(d, sizeof d, "%s: bass not root below anchor", f);
        fail(what, d);
    }
    const uint8_t *u = v->notes + v->bassCount;
    if (u[0] < anchor - 7 || u[0] > anchor + 4) {
        snprintf(d, sizeof d, "%s: lowest note outside anchor window", f);
        fail(what, d);
    }
    if (u[n - 1] - u[0] >= 12) {
        snprintf(d, sizeof d, "%s: not close position", f);
        fail(what, d);
    }
    uint16_t want = 0, got = 0;
    for (uint8_t i = 0; i < n; i++) {
        want |= (uint16_t)(1u << ((anchor + TONES[q][i]) % 12));
        got |= (uint16_t)(1u << (u[i] % 12));
        if (i && u[i] <= u[i - 1]) {
            snprintf(d, sizeof d, "%s: not ascending", f);
            fail(what, d);
        }
    }
    if (want != got) {
        snprintf(d, sizeof d, "%s: wrong chord tones", f);
        fail(what, d);
    }
}

static void testAnchoredVoicing() {
    printf("Anchored voicing\n");
    ChordVoicerConfig cfg;
    chordVoicerDefaults(&cfg);
    cfg.anchored = 1;

    // Exhaustive invariants: every anchor, quality, bass mode, from nothing and
    // from a previous chord far away.
    int checked = 0;
    const int before = g_failures;
    for (int bass = 0; bass < 2; bass++) {
        cfg.bassMode = bass ? CHORD_BASS_SELF : CHORD_BASS_EXTERNAL;
        for (int anchor = 24; anchor <= 108; anchor++) {
            for (int q = 0; q < CQ_ALL_COUNT; q++) {
                cfg.anchor = (uint8_t)anchor;
                ChordVoicing prevs[2];
                prevs[0].count = 0;
                prevs[0].bassCount = 0;
                const uint8_t far[4] = {40, 44, 47, 50};
                prevs[1].count = 4;
                prevs[1].bassCount = 0;
                memcpy(prevs[1].notes, far, 4);
                for (int p = 0; p < 2; p++) {
                    ChordVoicing v;
                    chordVoice((uint8_t)anchor, (ChordQuality)q, &cfg, p ? &prevs[1] : 0, &v);
                    checkAnchored(&v, (uint8_t)anchor, (ChordQuality)q, bass != 0, "invariants");
                    checked++;
                    if (g_failures - before > 5)
                        return;
                }
            }
        }
    }
    printf("  ok   %d voicings: all tones, close, in the anchor window\n", checked);

    // First chord is root position on the fingered note.
    cfg.bassMode = CHORD_BASS_EXTERNAL;
    ChordVoicing v, prev;
    char f[64];
    cfg.anchor = 60;
    chordVoice(60, CQ_MAJ, &cfg, 0, &v);
    formatV(&v, f, sizeof f);
    if (strcmp(f, "C4 E4 G4") != 0)
        fail("first chord root position", f);
    else
        printf("  ok   first chord C on C4         %s\n", f);

    // Octave follows the fingering.
    cfg.anchor = 72;
    chordVoice(72, CQ_MAJ, &cfg, 0, &v);
    formatV(&v, f, sizeof f);
    if (strcmp(f, "C5 E5 G5") != 0)
        fail("octave follows anchor", f);
    else
        printf("  ok   C on C5                     %s\n", f);

    // I - IV - V7 - I in C, fingered C4 F4 G4 C4: smooth voice leading.
    const struct {
        uint8_t note;
        ChordQuality q;
        const char *want;
    } prog[] = {
        {60, CQ_MAJ, "C4 E4 G4"},
        {65, CQ_MAJ, "C4 F4 A4"},
        {67, CQ_DOM7, "D4 F4 G4 B4"},
        {60, CQ_MAJ, "C4 E4 G4"},
    };
    prev.count = 0;
    prev.bassCount = 0;
    char line[160] = "";
    bool progOk = true;
    for (const auto &st : prog) {
        cfg.anchor = st.note;
        chordVoice(st.note, st.q, &cfg, prev.count ? &prev : 0, &v);
        formatV(&v, f, sizeof f);
        if (strcmp(f, st.want) != 0) {
            char d[96];
            snprintf(d, sizeof d, "got %s, want %s", f, st.want);
            fail("I-IV-V7-I voice leading", d);
            progOk = false;
        }
        strncat(line, f, sizeof line - strlen(line) - 1);
        strncat(line, " | ", sizeof line - strlen(line) - 1);
        prev = v;
    }
    if (progOk)
        printf("  ok   I-IV-V7-I  %s\n", line);

    // INVERSION ROOT: the fingered note is always the bottom of the chord, the
    // rest stacked close above it, whatever came before.
    cfg.rootPosition = 1;
    int rootChecked = 0;
    bool rootOk = true;
    for (int bass = 0; bass < 2 && rootOk; bass++) {
        cfg.bassMode = bass ? CHORD_BASS_SELF : CHORD_BASS_EXTERNAL;
        for (int anchor = 24; anchor <= 108 && rootOk; anchor++) {
            for (int q = 0; q < CQ_ALL_COUNT && rootOk; q++) {
                cfg.anchor = (uint8_t)anchor;
                ChordVoicing far;
                const uint8_t farNotes[4] = {40, 44, 47, 50};
                far.count = 4;
                far.bassCount = 0;
                memcpy(far.notes, farNotes, 4);
                chordVoice((uint8_t)anchor, (ChordQuality)q, &cfg, &far, &v);
                checkAnchored(&v, (uint8_t)anchor, (ChordQuality)q, bass != 0, "root invariants");
                const uint8_t *upper = v.notes + v.bassCount;
                const int n = v.count - v.bassCount;
                bool ok = n > 0 && upper[0] == anchor && upper[n - 1] - anchor < 12;
                for (int i = 1; i < n; i++)
                    ok = ok && upper[i] > upper[i - 1];
                if (!ok) {
                    formatV(&v, f, sizeof f);
                    char d[96];
                    snprintf(d, sizeof d, "anchor %d quality %d: %s", anchor, q, f);
                    fail("INVERSION ROOT", d);
                    rootOk = false;
                }
                rootChecked++;
            }
        }
    }
    if (rootOk)
        printf("  ok   ROOT: %d chords, fingered note always the bottom\n", rootChecked);

    const struct {
        uint8_t note;
        ChordQuality q;
        const char *want;
    } rootProg[] = {
        {60, CQ_MAJ, "C4 E4 G4"},
        {65, CQ_MAJ, "F4 A4 C5"},
        {67, CQ_DOM7, "G4 B4 D5 F5"},
        {57, CQ_MIN, "A3 C4 E4"},
    };
    cfg.bassMode = CHORD_BASS_EXTERNAL;
    prev.count = 0;
    prev.bassCount = 0;
    line[0] = 0;
    progOk = true;
    for (const auto &st : rootProg) {
        cfg.anchor = st.note;
        chordVoice(st.note, st.q, &cfg, prev.count ? &prev : 0, &v);
        formatV(&v, f, sizeof f);
        if (strcmp(f, st.want) != 0) {
            char d[96];
            snprintf(d, sizeof d, "got %s, want %s", f, st.want);
            fail("ROOT I-IV-V7-vi", d);
            progOk = false;
        }
        strncat(line, f, sizeof line - strlen(line) - 1);
        strncat(line, " | ", sizeof line - strlen(line) - 1);
        prev = v;
    }
    if (progOk)
        printf("  ok   ROOT I-IV-V7-vi  %s\n", line);
    cfg.rootPosition = 0;
}

// JAZZ with CHORD FROM KEY: the native jazz voicer, windows moved by octaves.
static void testJazzFollowsRegister() {
    printf("Jazz voicing following the fingering\n");
    static const uint8_t GUIDE[CQ_COUNT][2] = {{3, 9}, {3, 10}, {3, 10}, {4, 10}, {4, 11}, {5, 10}};
    int checked = 0, problems = 0, shifted = 0;
    for (int bass = 0; bass < 2; bass++) {
        for (int anchor = 30; anchor <= 100; anchor++) {
            const uint8_t pc = (uint8_t)(anchor % 12);
            for (int q = 0; q < CQ_COUNT; q++) {
                ChordVoicerConfig native, follow;
                chordVoicerDefaults(&native);
                native.bassMode = bass ? CHORD_BASS_SELF : CHORD_BASS_EXTERNAL;
                native.tempTenths = 0;
                follow = native;
                chordVoicerFollowRegister(&follow, (uint8_t)anchor);
                ChordVoicing a, b;
                chordVoice(pc, (ChordQuality)q, &native, 0, &a);
                chordVoice(pc, (ChordQuality)q, &follow, 0, &b);
                checked++;
                // Same shape, moved by whole octaves (0 at or below F4).
                int k = anchor < 54 ? 0 : (anchor - 54) / 12;
                if (k > 3)
                    k = 3;
                bool ok = (a.count == b.count) && (a.bassCount == b.bassCount);
                for (uint8_t i = 0; ok && i < a.count; i++)
                    ok = (b.notes[i] == a.notes[i] + 12 * k);
                // Guide tones present, ascending.
                bool g3 = false, g7 = false;
                for (uint8_t i = b.bassCount; i < b.count; i++) {
                    g3 |= (b.notes[i] % 12) == (pc + GUIDE[q][0]) % 12;
                    g7 |= (b.notes[i] % 12) == (pc + GUIDE[q][1]) % 12;
                    if (i && b.notes[i] <= b.notes[i - 1])
                        ok = false;
                }
                ok = ok && g3 && g7;
                if (k)
                    shifted++;
                if (!ok && problems++ < 3) {
                    char f[64], d[96];
                    formatV(&b, f, sizeof f);
                    snprintf(d, sizeof d, "anchor %d quality %d: %s", anchor, q, f);
                    fail("jazz follow", d);
                }
            }
        }
    }
    if (!problems)
        printf("  ok   %d voicings: native shape moved by octaves (%d moved), guide tones kept\n", checked, shifted);
}

// CHORD FROM ROLL, VOICING TRI: close triads in the fixed Bb2-C5 band.
static void testRollTriads() {
    printf("Close triads in the fixed register\n");
    ChordVoicerConfig cfg;
    chordVoicerDefaults(&cfg);
    cfg.simple = 1;
    const ChordQuality tri[] = {CQ_MAJ, CQ_MIN, CQ_DIM, CQ_SUS4};
    int problems = 0, pairs = 0;
    for (uint8_t r0 = 0; r0 < 12; r0++)
        for (ChordQuality q0 : tri) {
            ChordVoicing a;
            chordVoice(r0, q0, &cfg, 0, &a);
            for (uint8_t r1 = 0; r1 < 12; r1++)
                for (ChordQuality q1 : tri) {
                    ChordVoicing b;
                    chordVoice(r1, q1, &cfg, &a, &b);
                    pairs++;
                    bool ok = b.count == 3 && b.bassCount == 0 && b.notes[0] >= 46 && b.notes[0] <= 61 &&
                              b.notes[2] - b.notes[0] < 12;
                    uint16_t want = 0, got = 0;
                    for (int i = 0; i < 3; i++) {
                        want |= (uint16_t)(1u << ((r1 + TONES[q1][i]) % 12));
                        got |= (uint16_t)(1u << (b.notes[i] % 12));
                    }
                    ok = ok && want == got;
                    if (!ok && problems++ < 3) {
                        char f[64];
                        formatV(&b, f, sizeof f);
                        fail("roll triads", f);
                    }
                }
        }
    if (!problems)
        printf("  ok   %d triad-to-triad moves: right tones, close, within Bb2..C5\n", pairs);
}

// ------------------------------------------------------------------ player

struct NoteLog {
    int held[128];
    int ons, offs, bad;
};
static void logOn(uint8_t note, uint8_t, void *user) {
    NoteLog *l = (NoteLog *)user;
    if (l->held[note])
        l->bad++;
    l->held[note]++;
    l->ons++;
}
static void logOff(uint8_t note, void *user) {
    NoteLog *l = (NoteLog *)user;
    if (!l->held[note])
        l->bad++;
    else
        l->held[note]--;
    l->offs++;
}

static void testPlayer() {
    printf("Player with key mode roots\n");
    NoteLog log;
    memset(&log, 0, sizeof log);
    ChordPlayer p;
    chordPlayerInit(&p);
    ChordVoicerConfig cfg;
    chordVoicerDefaults(&cfg);
    cfg.anchored = 1;
    cfg.bassMode = CHORD_BASS_SELF;

    // Legato through roots and octave jumps, re-attacks, in a changing key.
    const uint8_t roots[] = {60, 65, 67, 79, 55, 60, 62, 74, 50, 57, 45, 60};
    uint8_t key = 0;
    for (int rep = 0; rep < 50; rep++) {
        for (uint8_t i = 0; i < sizeof roots; i++) {
            const uint8_t r = roots[i];
            cfg.anchor = r;
            if (chordPlayerWouldChange(&p, r, keyChordQuality(key, r % 12, rep & 1)) || p.activeRootPc != r)
                chordPlayerStart(&p, r, keyChordQuality(key, r % 12, rep & 1), 100, &cfg, logOn, logOff, &log);
            if ((i % 4) == 3)
                chordPlayerStop(&p, logOff, &log);
        }
        key = (uint8_t)((key + 5) % KEY_COUNT);
    }
    chordPlayerStop(&p, logOff, &log);
    int stuck = 0;
    for (int n = 0; n < 128; n++)
        stuck += log.held[n];
    char d[96];
    if (stuck || log.bad || log.ons != log.offs) {
        snprintf(d, sizeof d, "%d ons, %d offs, %d stuck, %d double", log.ons, log.offs, stuck, log.bad);
        fail("note balance", d);
    } else {
        printf("  ok   %d note-ons, all released, no doubles\n", log.ons);
    }

    // Octave move on the same pitch class is a new chord in key mode.
    chordPlayerInit(&p);
    memset(&log, 0, sizeof log);
    cfg.bassMode = CHORD_BASS_EXTERNAL;
    cfg.anchor = 60;
    chordPlayerStart(&p, 60, CQ_MAJ, 100, &cfg, logOn, logOff, &log);
    const bool changes = chordPlayerWouldChange(&p, 72, CQ_MAJ);
    if (!changes)
        fail("octave move", "player does not see C4 -> C5 as a change");
    cfg.anchor = 72;
    chordPlayerStart(&p, 72, CQ_MAJ, 100, &cfg, logOn, logOff, &log);
    char f[64];
    formatV(&p.sounding, f, sizeof f);
    if (changes && p.sounding.notes[0] >= 65)
        printf("  ok   C4 -> C5 roller move revoices up: %s\n", f);
    else if (changes)
        fail("octave move", f);
    chordPlayerStop(&p, logOff, &log);
}

int main() {
    testListening();
    testArpeggio();
    testDiatonic();
    testAnchoredVoicing();
    testJazzFollowsRegister();
    testRollTriads();
    testPlayer();
    if (g_failures) {
        printf("\n%d check(s) FAILED.\n", g_failures);
        return 1;
    }
    printf("\nAll key mode checks passed.\n");
    return 0;
}
