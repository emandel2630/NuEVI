// Host harness for blues keys and CHORD FROM MEL (melody harmonizer + block
// chord voicing). No Arduino, no Teensy.
//   make -C tools harmtest && ./tools/harmtest

#include <stdio.h>
#include <string.h>

#include "../NuEVI/chordname.h"
#include "../NuEVI/chordvoicer.h"
#include "../NuEVI/harmonizer.h"
#include "../NuEVI/keytracker.h"

static int g_failures = 0;

static void fail(const char *what, const char *detail) {
    g_failures++;
    printf("  FAIL %s: %s\n", what, detail);
}

static const char *const PC[12] = {"C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
static const char *const QN[CQ_ALL_COUNT] = {"dim7", "m7b5", "m7", "7", "maj7", "7sus", "", "m", "dim", "sus4"};

static void chordName(uint8_t root, ChordQuality q, char *out, size_t n) {
    snprintf(out, n, "%s%s", PC[root % 12], QN[q]);
}

static void noteName(int note, char *out, size_t n) {
    snprintf(out, n, "%s%d", PC[note % 12], note / 12 - 1);
}

static void voicingName(const ChordVoicing *v, char *out, size_t n) {
    out[0] = 0;
    for (uint8_t i = 0; i < v->count; i++) {
        char nn[8];
        noteName(v->notes[i], nn, sizeof nn);
        if (i)
            strncat(out, " ", n - strlen(out) - 1);
        strncat(out, nn, n - strlen(out) - 1);
    }
}

static void testBluesTables() {
    printf("Blues keys\n");
    const char *want[2] = {"C7 Db7 Dm7 Eb7 Em7 F7 F#dim7 G7 Ab7 A7 Bb7 Bdim7",
                           "Cm7 Db7 Dm7b5 Ebmaj7 Edim7 Fm7 F#dim7 G7 Ab7 Am7b5 Bb7 Bdim7"};
    for (int minor = 0; minor < 2; minor++) {
        const uint8_t key = (uint8_t)(KEY_BLUES + (minor ? KEY_MINOR : 0)); // C blues / C minor blues
        char got[160] = "";
        for (uint8_t r = 0; r < 12; r++) {
            char c[12];
            chordName(r, keyChordQuality(key, r, r & 1), c, sizeof c); // sevenths flag must not matter
            if (r)
                strncat(got, " ", sizeof got - strlen(got) - 1);
            strncat(got, c, sizeof got - strlen(got) - 1);
        }
        if (strcmp(got, want[minor]))
            fail(minor ? "C minor blues" : "C blues", got);
        else
            printf("  ok   %-13s %s\n", minor ? "C minor blues" : "C blues", got);
    }
    // Transposes, and the 24 tonal keys are untouched.
    const uint8_t fBlues = KEY_BLUES + 5;
    if (keyChordQuality(fBlues, 5, 0) != CQ_DOM7 || keyChordQuality(fBlues, 10, 0) != CQ_DOM7 ||
        keyChordQuality(fBlues, 0, 0) != CQ_DOM7 || keyChordQuality(0, 0, 1) != CQ_MAJ7 ||
        keyChordQuality(9 + KEY_MINOR, 9, 0) != CQ_MIN)
        fail("blues transposition", "F blues I/IV/V not all dominant, or tonal keys changed");
    else
        printf("  ok   F blues: F7 Bb7 C7; C major and A minor unchanged\n");
    if (!keyIsBlues(KEY_BLUES + 3) || keyIsBlues(23) || !keyIsMinor(KEY_BLUES + KEY_MINOR) || keyIsMinor(KEY_BLUES) ||
        strcmp(keyName(KEY_BLUES + 10), "Bb") || strcmp(keyName(KEY_BLUES + KEY_MINOR + 1), "C#m"))
        fail("blues key helpers", "keyIsBlues/keyIsMinor/keyName");
    // Transposition keeps the kind of key: TRANSPOSE Bb shows concert Bb as C.
    bool tOk = keyTransposed(10, 2) == 0 && keyTransposed(0, -2) == 10 && keyTransposed(KEY_MINOR + 1, 12) == KEY_MINOR + 1 &&
               keyTransposed(KEY_BLUES + KEY_MINOR + 10, 2) == KEY_BLUES + KEY_MINOR && keyTransposed(KEY_BLUES + 3, -15) == KEY_BLUES;
    for (int k = 0; tOk && k < KEY_ALL_COUNT; k++)
        for (int t = -12; tOk && t <= 12; t++) {
            const uint8_t w = keyTransposed((uint8_t)k, t);
            tOk = w / 12 == k / 12 && keyTransposed(w, -t) == k;
        }
    if (!tOk)
        fail("key transposition", "keyTransposed changed the kind of key or did not round-trip");
    else
        printf("  ok   transposition keeps major/minor/blues and round-trips (Bb> shows concert Bb as C)\n");
}

// Plays a melody through the harmonizer and the block voicer, phrase by phrase.
struct Note {
    uint8_t midi;
    bool phraseStart;
};

static void playTune(const char *what, uint8_t key, uint8_t voices, bool sevenths, const Note *tune, int n,
                     const char *wantChords) {
    Harmonizer h;
    harmonizerReset(&h);
    ChordVoicerConfig cfg;
    chordVoicerDefaults(&cfg);
    cfg.melodyTop = 1;
    cfg.melodyVoices = voices;
    char chords[256] = "";
    char voicings[512] = "";
    for (int i = 0; i < n; i++) {
        uint8_t root;
        ChordQuality q;
        harmonizerChoose(&h, key, tune[i].midi % 12, sevenths, tune[i].phraseStart, &root, &q);
        char c[12];
        chordName(root, q, c, sizeof c);
        if (i)
            strncat(chords, tune[i].phraseStart ? " | " : " ", sizeof chords - strlen(chords) - 1);
        strncat(chords, c, sizeof chords - strlen(chords) - 1);
        cfg.anchor = tune[i].midi;
        ChordVoicing v;
        chordVoice(root, q, &cfg, 0, &v);
        char vn[64];
        voicingName(&v, vn, sizeof vn);
        if (i)
            strncat(voicings, ", ", sizeof voicings - strlen(voicings) - 1);
        strncat(voicings, vn, sizeof voicings - strlen(voicings) - 1);
    }
    if (strcmp(chords, wantChords)) {
        char d[600];
        snprintf(d, sizeof d, "\n         got  %s\n         want %s", chords, wantChords);
        fail(what, d);
    } else {
        printf("  ok   %s\n         %s\n         %s\n", what, chords, voicings);
    }
}

static void testTunes() {
    printf("Melody harmonization\n");
    // "Here Comes the Bride" (Wagner, Bridal Chorus) in C, three phrases.
    const Note bride[] = {
        {67, true},  {72, false}, {72, false}, {72, false},                                     // G C C C
        {67, true},  {74, false}, {71, false}, {72, false},                                     // G D B C
        {67, true},  {72, false}, {77, false}, {77, false}, {76, false}, {74, false}, {72, false}, // G C F F E D C
        {71, false}, {72, false}, {74, false},                                                  // B C D
    };
    // Passing notes keep the chord (one per chord): the E over F, the B and
    // the first D over C. The C over G7 is an avoid note and resolves at once.
    // (In play a passing note held past MEL_PASSING_MS is re-harmonized.)
    playTune("Here Comes the Bride, C, TRI", 0, 3, false, bride, sizeof bride / sizeof bride[0],
             "C C C C | C G7 G7 C | C C F F F G7 C C C G7");
    playTune("Here Comes the Bride, C, 7TH", 0, 4, true, bride, sizeof bride / sizeof bride[0],
             "Cmaj7 Cmaj7 Cmaj7 Cmaj7 | Cmaj7 G7 G7 Cmaj7 | Cmaj7 Cmaj7 Fmaj7 Fmaj7 Fmaj7 Fmaj7 Fmaj7 G7 Cmaj7 Cmaj7");

    // Outside the key: secondary dominants.
    const Note chroma[] = {{72, true}, {66, false}, {67, false}, {70, false}, {69, false}, {68, false}, {69, false}};
    playTune("C, F# G Bb A G# A: secondary dominants", 0, 4, true, chroma, 7,
             "Cmaj7 D7 G7 C7 Fmaj7 E7 Am7");

    // A blues line in C blues: stays on C7 through the blue notes, then F7.
    // G is F7's 9th, so the change to G7 comes on the B (no look-ahead).
    const Note blues[] = {
        {72, true},  {75, false}, {76, false}, {79, false}, {82, false}, {72, false}, // C Eb E G Bb C
        {77, false}, {81, false}, {75, false},                                        // F A Eb
        {79, false}, {83, false}, {74, false}, {77, false},                           // G B D F
        {72, true},  {75, false}, {78, false}, {79, false},                           // C Eb Gb G
    };
    playTune("C blues line", KEY_BLUES, 3, false, blues, sizeof blues / sizeof blues[0],
             "C7 C7 C7 C7 C7 C7 F7 F7 F7 F7 G7 G7 G7 | C7 C7 C7 C7");
}

static void testVoicings() {
    printf("Block chord voicings\n");
    ChordVoicerConfig cfg;
    chordVoicerDefaults(&cfg);
    cfg.melodyTop = 1;
    const struct {
        uint8_t root;
        ChordQuality q;
        uint8_t melody, voices, drop2, bass;
        const char *want;
    } cases[] = {
        {0, CQ_MAJ, 67, 3, 0, 0, "C4 E4 G4"},
        {0, CQ_MAJ, 72, 3, 0, 0, "E4 G4 C5"},
        {7, CQ_DOM7, 74, 3, 0, 0, "F4 B4 D5"},
        {0, CQ_DOM7, 75, 3, 0, 0, "E4 Bb4 Eb5"},         // C7#9: the blue third on top
        {0, CQ_DOM7, 72, 4, 0, 0, "E4 G4 Bb4 C5"},       // four-way close
        {0, CQ_MAJ7, 72, 4, 0, 0, "E4 G4 A4 C5"},        // C6, not Cmaj7, under a C melody
        {0, CQ_MAJ7, 76, 4, 0, 0, "G4 A4 C5 E5"},        // C6
        {0, CQ_MAJ7, 76, 4, 1, 0, "C4 G4 A4 E5"},        // drop 2
        {0, CQ_MAJ7, 71, 4, 0, 0, "C4 E4 G4 B4"},        // melody on the 7th: Cmaj7
        {0, CQ_DOM7, 72, 4, 0, 1, "C3 E4 G4 Bb4 C5"},    // with the root in the bass
    };
    for (const auto &c : cases) {
        cfg.anchor = c.melody;
        cfg.melodyVoices = c.voices;
        cfg.melodyDrop2 = c.drop2;
        cfg.bassMode = c.bass ? CHORD_BASS_SELF : CHORD_BASS_EXTERNAL;
        ChordVoicing v;
        chordVoice(c.root, c.q, &cfg, 0, &v);
        char got[64], what[48], mn[8];
        voicingName(&v, got, sizeof got);
        char cn[12];
        chordName(c.root, c.q, cn, sizeof cn);
        noteName(c.melody, mn, sizeof mn);
        snprintf(what, sizeof what, "%s under %s%s%s", cn, mn, c.drop2 ? " drop2" : "", c.bass ? " +bass" : "");
        if (strcmp(got, c.want)) {
            char d[128];
            snprintf(d, sizeof d, "got %s, want %s", got, c.want);
            fail(what, d);
        } else {
            printf("  ok   %-26s %s\n", what, got);
        }
    }
}

// Every key, every melody note, random phrasing: the melody always fits the
// chord, and the voicing has the melody on top with the right number of
// distinct voices beneath it.
static void testInvariants() {
    printf("Invariants\n");
    uint32_t rng = 2024;
    auto rnd = [&](uint32_t n) {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return rng % n;
    };
    long checked = 0;
    const int before = g_failures;
    for (uint8_t key = 0; key < KEY_ALL_COUNT; key++) {
        for (int sev = 0; sev < 2; sev++) {
            Harmonizer h;
            harmonizerReset(&h);
            for (int i = 0; i < 400; i++) {
                const uint8_t melody = (uint8_t)(30 + rnd(70));
                uint8_t root;
                ChordQuality q;
                harmonizerChoose(&h, key, melody % 12, sev != 0, rnd(6) == 0, &root, &q);
                char d[160], cn[12];
                chordName(root, q, cn, sizeof cn);
                if (!harmonizerFits(key, root, q, melody % 12) && !h.passing) {
                    snprintf(d, sizeof d, "key %d: %s under %s", key, cn, PC[melody % 12]);
                    fail("melody fits chord", d);
                }
                if (h.passing) {
                    // Held: resolved to a chord it fits.
                    Harmonizer r = h;
                    harmonizerResolve(&r, key, melody % 12, sev != 0, &root, &q);
                    if (!harmonizerFits(key, root, q, melody % 12) || r.passing) {
                        chordName(root, q, cn, sizeof cn);
                        snprintf(d, sizeof d, "key %d: resolved %s under %s", key, cn, PC[melody % 12]);
                        fail("held passing note resolves", d);
                    }
                }
                for (uint8_t voices = 3; voices <= 4; voices++)
                    for (uint8_t drop = 0; drop < 2; drop++)
                        for (uint8_t bass = 0; bass < 2; bass++) {
                            ChordVoicerConfig cfg;
                            chordVoicerDefaults(&cfg);
                            cfg.melodyTop = 1;
                            cfg.anchor = melody;
                            cfg.melodyVoices = voices;
                            cfg.melodyDrop2 = drop;
                            cfg.bassMode = bass ? CHORD_BASS_SELF : CHORD_BASS_EXTERNAL;
                            ChordVoicing v;
                            chordVoice(root, q, &cfg, 0, &v);
                            const uint8_t upper = (uint8_t)(v.count - v.bassCount);
                            // Below about C2 there is no room for a bass under the voices.
                            const bool wantBass = bass && (melody >= 36 || v.bassCount);
                            bool ok = v.count >= 1 && v.notes[v.count - 1] == melody && upper == voices &&
                                      v.bassCount == (wantBass ? 1 : 0);
                            for (uint8_t j = 1; ok && j < v.count; j++)
                                ok = v.notes[j] > v.notes[j - 1];
                            ok = ok && melody - v.notes[v.bassCount] <= 24;
                            if (wantBass && ok)
                                ok = v.notes[0] % 12 == root;
                            if (!ok) {
                                char vn[64];
                                voicingName(&v, vn, sizeof vn);
                                snprintf(d, sizeof d, "%s under %d (%d voices, drop %d, bass %d): %s", cn, melody,
                                         voices, drop, bass, vn);
                                fail("voicing", d);
                            }
                            checked++;
                        }
                if (g_failures - before > 5)
                    return;
            }
        }
    }
    printf("  ok   %ld voicings over all 48 keys: melody fits, on top, voices distinct\n", checked);
}

static void testNames() {
    printf("Chord names and numerals\n");
    const struct {
        uint8_t root;
        ChordQuality q;
        uint8_t key;
        int transpose;
        const char *name, *roman;
    } cases[] = {
        {0, CQ_MAJ7, 0, 0, "Cmaj7", "Imaj7"},
        {2, CQ_MIN7, 0, 0, "Dm7", "ii7"},
        {7, CQ_DOM7, 0, 0, "G7", "V7"},
        {11, CQ_M7B5, 0, 0, "Bm7b5", "vii7b5"},
        {9, CQ_DOM7, 0, 0, "A7", "V7/ii"},
        {4, CQ_DOM7, 0, 0, "E7", "V7/vi"},
        {2, CQ_DOM7, 0, 0, "D7", "V7/V"},
        {0, CQ_DOM7, 0, 0, "C7", "V7/IV"},
        {1, CQ_DOM7, 0, 0, "Db7", "bII7"},
        {6, CQ_DIM7, 0, 0, "F#dim7", "#ivo7"},
        {8, CQ_MAJ7, 0, 0, "Abmaj7", "bVImaj7"},
        // "There Will Never Be Another You", Eb
        {7, CQ_DOM7, 3, 0, "G7", "V7/vi"},
        {10, CQ_MIN7, 3, 0, "Bbm7", "v7"},
        {3, CQ_DOM7, 3, 0, "Eb7", "V7/IV"},
        {5, CQ_DOM7, 3, 0, "F7", "V7/V"},
        {1, CQ_DOM7, 3, 0, "Db7", "bVII7"},
        {2, CQ_M7B5, 3, 0, "Dm7b5", "vii7b5"},
        // Minor key: C minor
        {0, CQ_MIN7, KEY_MINOR, 0, "Cm7", "i7"},
        {2, CQ_M7B5, KEY_MINOR, 0, "Dm7b5", "ii7b5"},
        {3, CQ_MAJ7, KEY_MINOR, 0, "Ebmaj7", "bIIImaj7"},
        {7, CQ_DOM7, KEY_MINOR, 0, "G7", "V7"},
        {0, CQ_DOM7, KEY_MINOR, 0, "C7", "V7/iv"},
        // Blues: dominant sevenths without secondary labels
        {5, CQ_DOM7, KEY_BLUES, 0, "F7", "IV7"},
        {9, CQ_DOM7, KEY_BLUES, 0, "A7", "VI7"},
        // Sharp keys spell with sharps
        {6, CQ_MIN7, 2, 0, "F#m7", "iii7"},
        {1, CQ_M7B5, 2, 0, "C#m7b5", "vii7b5"},
        {10, CQ_DOM7, 6, 0, "A#7", "V7/vi"}, // in F#, spelled A#
        // TRANSPOSE Bb>: concert Bb (written C) - concert G7 is written A7
        {7, CQ_DOM7, 10, -2, "A7", "V7/ii"},
        {10, CQ_MAJ7, 10, -2, "Cmaj7", "Imaj7"},
        // Triads
        {0, CQ_MAJ, 0, 0, "C", "I"},
        {9, CQ_MIN, 0, 0, "Am", "vi"},
        {11, CQ_DIM, 0, 0, "Bdim", "viio"},
    };
    for (const auto &c : cases) {
        char name[16], roman[16];
        chordNameStr(c.root, c.q, c.key, c.transpose, name, sizeof name);
        chordRomanStr(c.root, c.q, c.key, roman, sizeof roman);
        // Fits the display: 6 characters at size 3, 8 at size 2.
        if (strcmp(name, c.name) || strcmp(roman, c.roman) || strlen(name) > 6 || strlen(roman) > 8) {
            char d[96];
            snprintf(d, sizeof d, "got %s / %s, want %s / %s", name, roman, c.name, c.roman);
            fail("chord name", d);
        } else {
            printf("  ok   %-7s %-8s (key %s%s)\n", name, roman, keyName(c.key), c.transpose ? ", Bb>" : "");
        }
    }
    // Every root, quality, key and transposition fits the display.
    size_t longest = 0, longestRoman = 0;
    for (int k = 0; k < KEY_ALL_COUNT; k++)
        for (int r = 0; r < 12; r++)
            for (int q = 0; q < CQ_ALL_COUNT; q++)
                for (int t = -11; t <= 11; t++) {
                    char name[16], roman[16];
                    chordNameStr((uint8_t)r, (ChordQuality)q, (uint8_t)k, t, name, sizeof name);
                    chordRomanStr((uint8_t)r, (ChordQuality)q, (uint8_t)k, roman, sizeof roman);
                    if (strlen(name) > longest)
                        longest = strlen(name);
                    if (strlen(roman) > longestRoman)
                        longestRoman = strlen(roman);
                }
    if (longest > 6 || longestRoman > 8)
        fail("name lengths", "too long for the display");
    else
        printf("  ok   all 48 keys x 12 roots x 10 qualities x transpositions: names <= %zu, numerals <= %zu chars\n",
               longest, longestRoman);
}

static void testBarbershop() {
    printf("Barbershop\n");
    ChordVoicerConfig cfg;
    chordVoicerDefaults(&cfg);
    cfg.barbershop = 1;
    const struct {
        uint8_t root;
        ChordQuality q;
        uint8_t anchor, lead;
        const char *want;
    } cases[] = {
        {0, CQ_DOM7, 48, 0, "C3 G3 Bb3 E4"},   // the barbershop seventh
        {0, CQ_MAJ, 48, 0, "C3 G3 C4 E4"},     // triad: root doubled
        {7, CQ_DOM7, 55, 0, "G3 D4 F4 B4"},
        {0, CQ_DOM7, 64, 1, "C3 Bb3 E4 G4"},   // lead E: bari 7th below, tenor 5th above
        {7, CQ_DOM7, 71, 1, "G3 F4 B4 D5"},
        {0, CQ_MAJ, 67, 1, "C3 E4 G4 C5"},     // lead G: tenor root above, bari 3rd below
    };
    for (const auto &c : cases) {
        cfg.anchor = c.anchor;
        cfg.melodyTop = c.lead;
        ChordVoicing v;
        chordVoice(c.root, c.q, &cfg, 0, &v);
        char got[64], cn[12], what[48];
        voicingName(&v, got, sizeof got);
        chordName(c.root, c.q, cn, sizeof cn);
        char an[8];
        noteName(c.anchor, an, sizeof an);
        snprintf(what, sizeof what, "%s, %s %s", cn, c.lead ? "lead" : "bass", an);
        if (strcmp(got, c.want)) {
            char d[96];
            snprintf(d, sizeof d, "got %s, want %s", got, c.want);
            fail(what, d);
        } else {
            printf("  ok   %-18s %s\n", what, got);
        }
    }
    // Invariants: four voices, ascending; root mode has the root in the bass;
    // lead mode has the melody second from the top and the root in the bass.
    long checked = 0;
    const int before = g_failures;
    for (int lead = 0; lead < 2; lead++)
        for (int a = 30; a <= 100; a++)
            for (int r = 0; r < 12; r++)
                for (int q = 0; q < CQ_ALL_COUNT; q++) {
                    cfg.anchor = (uint8_t)a;
                    cfg.melodyTop = (uint8_t)lead;
                    ChordVoicing v;
                    chordVoice((uint8_t)r, (ChordQuality)q, &cfg, 0, &v);
                    bool ok = v.count == 4 && v.notes[0] % 12 == r;
                    for (int i = 1; ok && i < 4; i++)
                        ok = v.notes[i] > v.notes[i - 1];
                    if (ok && lead)
                        ok = v.notes[2] == (a < 36 ? a + 12 * ((36 - a + 11) / 12) : a);
                    if (ok && !lead)
                        ok = v.notes[3] - v.notes[0] <= 26;
                    if (!ok && g_failures - before < 4) {
                        char vn[64], d[128];
                        voicingName(&v, vn, sizeof vn);
                        snprintf(d, sizeof d, "root %d quality %d anchor %d lead %d: %s", r, q, a, lead, vn);
                        fail("barbershop invariant", d);
                    }
                    checked++;
                }
    if (g_failures == before)
        printf("  ok   %ld quartets: four voices, root in the bass, lead second from the top\n", checked);
}

// Melody mode played legato, the way the firmware does it: harmonizer (with
// passing notes) -> voicer with the previous chord -> player revoice.
static char g_events[256];
static void evOn(uint8_t n, uint8_t, void *) {
    char b[8];
    noteName(n, b, sizeof b);
    strncat(g_events, "+", sizeof g_events - strlen(g_events) - 1);
    strncat(g_events, b, sizeof g_events - strlen(g_events) - 1);
    strncat(g_events, " ", sizeof g_events - strlen(g_events) - 1);
}
static void evOff(uint8_t, void *) {}

static void playLine(const char *what, const int *mel, int n, bool barb, const char *wantVoicings,
                     const char *wantAttacks) {
    Harmonizer h;
    harmonizerReset(&h);
    ChordPlayer p;
    chordPlayerInit(&p);
    char voicings[512] = "", attacks[512] = "";
    for (int i = 0; i < n; i++) {
        uint8_t r;
        ChordQuality q;
        harmonizerChoose(&h, 0, (uint8_t)(mel[i] % 12), !barb, i == 0, &r, &q);
        if (barb && q == CQ_MAJ7)
            q = CQ_MAJ;
        ChordVoicerConfig cfg;
        chordVoicerDefaults(&cfg);
        cfg.barbershop = barb;
        cfg.melodyTop = 1;
        cfg.melodyVoices = 4;
        cfg.anchor = (uint8_t)mel[i];
        cfg.melodyHold = h.passing;
        g_events[0] = 0;
        if (i == 0)
            chordPlayerStart(&p, r, q, 100, &cfg, evOn, evOff, nullptr);
        else
            chordPlayerRevoice(&p, r, q, 100, &cfg, evOn, evOff, nullptr);
        char vn[64];
        voicingName(&p.sounding, vn, sizeof vn);
        if (i) {
            strncat(voicings, ", ", sizeof voicings - strlen(voicings) - 1);
            strncat(attacks, "| ", sizeof attacks - strlen(attacks) - 1);
        }
        strncat(voicings, vn, sizeof voicings - strlen(voicings) - 1);
        strncat(attacks, g_events, sizeof attacks - strlen(attacks) - 1);
    }
    if (strcmp(voicings, wantVoicings) || (wantAttacks && strcmp(attacks, wantAttacks))) {
        char d[1400];
        snprintf(d, sizeof d, "\n         got  %s\n              %s\n         want %s\n              %s", voicings,
                 attacks, wantVoicings, wantAttacks ? wantAttacks : "");
        fail(what, d);
    } else {
        printf("  ok   %s\n         %s\n         attacks %s\n", what, voicings, attacks);
    }
}

static void testQuartetLines() {
    printf("Melody lines, legato\n");
    // The bass holds its octave while the chord stays; the bari and tenor
    // move to the nearest notes, one voice at a time.
    const int arp[] = {64, 67, 72, 67, 64};
    playLine("BARB arpeggio E G C G E over C: bass stays C3", arp, 5, true,
             "C3 C4 E4 G4, C3 E4 G4 C5, C3 G4 C5 E5, C3 E4 G4 C5, C3 C4 E4 G4",
             "+C3 +C4 +E4 +G4 | +C5 | +E5 | +E4 | +C4 ");
    // D and G are passing notes: only the lead moves, nothing else is attacked.
    const int scale[] = {60, 62, 64, 65, 67, 69, 71, 72};
    playLine("BARB scale C4-C5: passing notes move the lead alone", scale, 8, true,
             "C3 G3 C4 E4, C3 G3 D4 E4, C3 C4 E4 G4, F3 C4 F4 A4, F3 C4 G4 A4, F3 F4 A4 C5, G3 F4 B4 D5, "
             "C4 G4 C5 E5",
             "+C3 +G3 +C4 +E4 | +D4 | +C4 +G4 | +F3 +F4 +A4 | +G4 | +F4 +C5 | +G3 +B4 +D5 | +C4 +G4 +C5 +E5 ");
    playLine("7TH block scale C4-C5", scale, 8, false,
             "E3 G3 A3 C4, E3 G3 A3 D4, G3 A3 C4 E4, A3 C4 D4 F4, A3 C4 D4 G4, C4 D4 F4 A4, D4 F4 G4 B4, "
             "E4 G4 A4 C5",
             nullptr);

    // Invariants over random melodic lines (mostly steps, some leaps): four
    // voices, ascending, lead second from the top, root in the bass, and the
    // bass no lower than C1 and within two octaves of the bari.
    uint32_t rng = 7;
    auto rnd = [&](int m) {
        rng = rng * 1103515245u + 12345u;
        return (int)((rng >> 16) % (uint32_t)m);
    };
    long checked = 0;
    const int before = g_failures;
    for (uint8_t key = 0; key < KEY_ALL_COUNT; key++) {
        Harmonizer h;
        harmonizerReset(&h);
        ChordPlayer p;
        chordPlayerInit(&p);
        int mel = 60 + rnd(12);
        for (int i = 0; i < 600; i++) {
            const int r = rnd(10);
            mel += r < 7 ? (rnd(2) ? 1 : -1) * (1 + rnd(2)) : (rnd(2) ? 1 : -1) * (3 + rnd(6));
            if (mel < 50) mel += 12;
            if (mel > 84) mel -= 12;
            const bool phrase = rnd(12) == 0;
            uint8_t root;
            ChordQuality q;
            harmonizerChoose(&h, key, (uint8_t)(mel % 12), false, phrase, &root, &q);
            if (h.passing && rnd(3) == 0) // held: the firmware resolves it
                harmonizerResolve(&h, key, (uint8_t)(mel % 12), false, &root, &q);
            if (q == CQ_MAJ7)
                q = CQ_MAJ;
            ChordVoicerConfig cfg;
            chordVoicerDefaults(&cfg);
            cfg.barbershop = 1;
            cfg.melodyTop = 1;
            cfg.anchor = (uint8_t)mel;
            cfg.melodyHold = h.passing;
            if (phrase)
                chordPlayerStart(&p, root, q, 100, &cfg, evOn, evOff, nullptr);
            else
                chordPlayerRevoice(&p, root, q, 100, &cfg, evOn, evOff, nullptr);
            const ChordVoicing &v = p.sounding;
            bool ok = v.count == 4 && v.bassCount == 1 && v.notes[2] == mel && v.notes[0] % 12 == root &&
                      v.notes[0] >= 24 && v.notes[1] - v.notes[0] <= 24;
            for (int k = 1; ok && k < 4; k++)
                ok = v.notes[k] > v.notes[k - 1];
            if (!ok && g_failures - before < 4) {
                char vn[64], d[128];
                voicingName(&v, vn, sizeof vn);
                snprintf(d, sizeof d, "key %d step %d root %d q %d melody %d: %s", key, i, root, q, mel, vn);
                fail("legato quartet invariant", d);
            }
            checked++;
        }
    }
    if (g_failures == before)
        printf("  ok   %ld legato quartets: shape kept, bass on the root within two octaves of the bari\n", checked);
}

// CHANGE PLATES in PLAY MEL: a chord of the asked type that holds the melody.
static void testTyped() {
    printf("Plates in melody mode (chord type asked for)\n");
    const struct {
        uint8_t key, melody;
        ChordQuality want;
        int from;
        ChordQuality fromQ;
        const char *expect;
    } cases[] = {
        {0, 0, CQ_DOM7, -1, CQ_MAJ, "D7"},      // C on top, up: V7/V
        {0, 11, CQ_DOM7, -1, CQ_MAJ, "G7"},     // B: the V7 itself
        {0, 8, CQ_DOM7, -1, CQ_MAJ, "E7"},      // G#: V7/vi
        {0, 4, CQ_MIN7, 0, CQ_MAJ7, "Am7"},     // E, down, after C
        {0, 8, CQ_MIN7, 0, CQ_MAJ7, "Fm7"},     // Ab: the borrowed iv
        {0, 8, CQ_MAJ7, -1, CQ_MAJ, "Abmaj7"},  // Ab, pinky: bVI
        {0, 10, CQ_MAJ7, -1, CQ_MAJ, "Bbmaj7"}, // Bb, pinky: bVII
        {0, 6, CQ_MAJ7, -1, CQ_MAJ, "Dmaj7"},   // F#, pinky: II
        {0, 5, CQ_M7B5, -1, CQ_MAJ, "Bm7b5"},   // pinky + up: vii
        {0, 0, CQ_M7B5, -1, CQ_MAJ, "Dm7b5"},   // the ii of a minor ii-V
        {0, 8, CQ_DIM7, -1, CQ_MAJ, "Bdim7"},   // pinky + down: leading-tone dim
        {0, 6, CQ_DIM7, 5, CQ_MAJ7, "F#dim7"},  // passing #iv-o7 after F
    };
    for (const auto &c : cases) {
        Harmonizer h;
        harmonizerReset(&h);
        if (c.from >= 0) {
            h.valid = 1;
            h.rootPc = (uint8_t)c.from;
            h.quality = (uint8_t)c.fromQ;
        }
        uint8_t r;
        ChordQuality q;
        harmonizerChooseTyped(&h, c.key, c.melody, true, c.want, &r, &q);
        char got[12], what[48];
        chordNameStr(r, q, c.key, 0, got, sizeof got);
        snprintf(what, sizeof what, "key %s, %s on top, want %s", keyName(c.key), PC[c.melody], c.expect);
        if (strcmp(got, c.expect)) {
            char d[64];
            snprintf(d, sizeof d, "got %s", got);
            fail(what, d);
        } else {
            printf("  ok   %-34s %s\n", what, got);
        }
    }
    // Every key, melody and type: the chord is of that type and holds the
    // melody; held over a following note that fits, it stays.
    const int before = g_failures;
    long n = 0;
    for (uint8_t key = 0; key < KEY_ALL_COUNT; key++)
        for (uint8_t m = 0; m < 12; m++)
            for (int w = 0; w < CQ_COUNT; w++) {
                if (w == CQ_SUS7)
                    continue;
                Harmonizer h;
                harmonizerReset(&h);
                uint8_t r, r2;
                ChordQuality q, q2;
                harmonizerChooseTyped(&h, key, m, true, (ChordQuality)w, &r, &q);
                int8_t iv[4];
                const uint8_t tn = chordQualityTones(q, iv);
                bool holds = false;
                for (uint8_t i = 0; i < tn; i++)
                    holds |= (r + iv[i]) % 12 == m;
                const uint8_t other = (uint8_t)((r + iv[tn - 1]) % 12);
                harmonizerChooseTyped(&h, key, other, true, (ChordQuality)w, &r2, &q2);
                if ((q != (ChordQuality)w || !holds || r2 != r) && g_failures - before < 4) {
                    char d[96];
                    snprintf(d, sizeof d, "key %d melody %d type %d -> root %d q %d, then %d", key, m, w, r, q, r2);
                    fail("typed chord holds the melody", d);
                }
                n++;
            }
    if (g_failures == before)
        printf("  ok   %ld typed choices: right type, melody in it, kept while it fits\n", n);
}

int main() {
    testNames();
    testBarbershop();
    testQuartetLines();
    testTyped();
    testBluesTables();
    testTunes();
    testVoicings();
    testInvariants();
    if (g_failures) {
        printf("\n%d check(s) FAILED.\n", g_failures);
        return 1;
    }
    printf("\nAll blues / melody checks passed.\n");
    return 0;
}
