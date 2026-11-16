// Host harness for chordfx (strum + arpeggiator), driven with a fake clock.
//   make -C tools fxtest && ./tools/fxtest

#include <stdio.h>
#include <string.h>

#include "../NuEVI/chordfx.h"
#include "../NuEVI/chordvoicer.h"

static int g_failures = 0;

static void fail(const char *what, const char *detail) {
    g_failures++;
    printf("  FAIL %s: %s\n", what, detail);
}

// Records MIDI with timestamps and checks the stream is well formed.
struct Log {
    uint32_t now;
    int held[128];
    int ons, offs, doubleOn, strayOff;
    struct Ev {
        uint32_t t;
        uint8_t on, note;
    } ev[4096];
    int n;
};
static void logOn(uint8_t note, uint8_t, void *u) {
    Log *l = (Log *)u;
    if (l->held[note])
        l->doubleOn++;
    l->held[note]++;
    l->ons++;
    if (l->n < 4096)
        l->ev[l->n++] = {l->now, 1, note};
}
static void logOff(uint8_t note, void *u) {
    Log *l = (Log *)u;
    if (!l->held[note])
        l->strayOff++;
    else
        l->held[note]--;
    l->offs++;
    if (l->n < 4096)
        l->ev[l->n++] = {l->now, 0, note};
}
static int stuck(const Log *l) {
    int s = 0;
    for (int i = 0; i < 128; i++)
        s += l->held[i];
    return s;
}
static void runTo(ChordFx *fx, Log *l, uint32_t until) {
    while (l->now < until) {
        l->now++;
        chordFxService(fx, l->now, logOn, logOff, l);
    }
}

static void testPatterns() {
    printf("Arp patterns\n");
    struct Case {
        const char *what;
        uint8_t mode, n;
        const char *want;
    } cases[] = {
        {"UP 4", CHORD_ARP_UP, 4, "0123012301"},
        {"DOWN 4", CHORD_ARP_DOWN, 4, "3210321032"},
        {"UPDOWN 4", CHORD_ARP_UPDOWN, 4, "0123210123"},
        {"UPDOWN 3", CHORD_ARP_UPDOWN, 3, "0121012101"},
        {"UP 1", CHORD_ARP_UP, 1, "0000000000"},
    };
    for (const Case &c : cases) {
        char got[16] = "";
        uint32_t rng = 1;
        for (int s = 0; s < 10; s++)
            got[s] = (char)('0' + chordArpIndex(c.mode, c.n, (uint16_t)s, 0, &rng));
        got[10] = 0;
        if (strcmp(got, c.want))
            fail(c.what, got);
        else
            printf("  ok   %-10s %s\n", c.what, got);
    }
    // RANDOM: never repeats, covers every note.
    uint32_t rng = 12345;
    uint8_t last = 0;
    int seen[8] = {0}, repeats = 0;
    for (int s = 0; s < 2000; s++) {
        uint8_t i = chordArpIndex(CHORD_ARP_RANDOM, 5, (uint16_t)s, last, &rng);
        if (i == last && s)
            repeats++;
        if (i < 8)
            seen[i]++;
        last = i;
    }
    bool cover = true;
    for (int i = 0; i < 5; i++)
        cover &= seen[i] > 250;
    if (repeats || !cover)
        fail("RANDOM 5", "repeats or uneven coverage");
    else
        printf("  ok   RANDOM 5   no repeats in 2000 steps, all notes ~equally\n");

    if (chordArpStepMs(120, 2) != 125 || chordArpStepMs(120, 0) != 250 || chordArpStepMs(90, 1) != 222)
        fail("step ms", "tempo maths");
    else
        printf("  ok   120 BPM 1/16 = 125 ms, 1/8 = 250 ms; 90 BPM 1/8T = 222 ms\n");
}

static void testStrum() {
    printf("Strum\n");
    ChordFx fx;
    chordFxInit(&fx);
    fx.strumMs = 20;
    Log l;
    memset(&l, 0, sizeof l);
    const uint8_t notes[4] = {48, 52, 55, 59};
    for (uint8_t i = 0; i < 4; i++)
        chordFxNoteOn(&fx, notes[i], 90, i, l.now, logOn, &l);
    runTo(&fx, &l, 100);
    bool ok = l.n == 4;
    for (int i = 0; ok && i < 4; i++)
        ok = l.ev[i].on && l.ev[i].note == notes[i] && l.ev[i].t == (uint32_t)(20 * i);
    if (!ok)
        fail("C maj7 at 20 ms", "notes not at 0/20/40/60 ms lowest first");
    else
        printf("  ok   C maj7 at 20 ms: 0, 20, 40, 60 ms, lowest first\n");
    for (uint8_t i = 0; i < 4; i++)
        chordFxNoteOff(&fx, notes[i], logOff, &l);

    // Released mid-strum: unsent notes are cancelled, never turned off.
    memset(&l, 0, sizeof l);
    for (uint8_t i = 0; i < 4; i++)
        chordFxNoteOn(&fx, notes[i], 90, i, l.now, logOn, &l);
    runTo(&fx, &l, 30);
    for (uint8_t i = 0; i < 4; i++)
        chordFxNoteOff(&fx, notes[i], logOff, &l);
    runTo(&fx, &l, 200);
    if (l.ons != 2 || l.offs != 2 || stuck(&l) || l.strayOff)
        fail("released at 30 ms", "pending notes leaked");
    else
        printf("  ok   released at 30 ms: 2 sent, 2 cancelled, nothing hangs\n");
}

static void testArpTiming() {
    printf("Arp timing\n");
    ChordFx fx;
    chordFxInit(&fx);
    Log l;
    memset(&l, 0, sizeof l);
    ChordVoicing c = {{60, 64, 67, 0, 0}, 3, 0};
    chordFxArpStart(&fx, &c, CHORD_ARP_UP, 1, 100, 0, 80, 1, l.now, logOn, logOff, &l);
    runTo(&fx, &l, 399);
    // Expect: on60@0 off@75 on64@100 off@175 on67@200 off@275 on60@300 off@375
    const struct {
        uint32_t t;
        uint8_t on, note;
    } want[] = {{0, 1, 60}, {75, 0, 60}, {100, 1, 64}, {175, 0, 64}, {200, 1, 67}, {275, 0, 67}, {300, 1, 60}, {375, 0, 60}};
    bool ok = l.n == 8;
    for (int i = 0; ok && i < 8; i++)
        ok = l.ev[i].t == want[i].t && l.ev[i].on == want[i].on && l.ev[i].note == want[i].note;
    if (!ok)
        fail("UP 100 ms", "wrong times or notes");
    else
        printf("  ok   UP at 100 ms: C E G C on the grid, 75%% gate\n");

    // Chord change mid-pattern keeps the grid and continues the pattern.
    ChordVoicing f = {{65, 69, 72, 0, 0}, 3, 0};
    chordFxArpStart(&fx, &f, CHORD_ARP_UP, 1, 100, 0, 80, 0, l.now, logOn, logOff, &l);
    const int before = l.n;
    runTo(&fx, &l, 500);
    ok = l.n > before && l.ev[before].on && l.ev[before].t == 400 && l.ev[before].note == 69;
    if (!ok)
        fail("chord change", "pattern or grid restarted");
    else
        printf("  ok   F chord mid-pattern: next step on time, pattern continues (A)\n");
    chordFxArpStop(&fx, logOff, &l);
    if (stuck(&l) || l.strayOff || l.doubleOn)
        fail("arp stop", "notes left");

    // One-shot (key-set confirmation): C E G once, G held until stop.
    chordFxInit(&fx);
    memset(&l, 0, sizeof l);
    chordFxArpStart(&fx, &c, CHORD_ARP_UP, 1, 110, 1, 80, 1, l.now, logOn, logOff, &l);
    runTo(&fx, &l, 1000);
    ok = l.ons == 3 && l.offs == 2 && l.held[67] == 1;
    chordFxArpStop(&fx, logOff, &l);
    ok = ok && !stuck(&l);
    if (!ok)
        fail("one-shot", "C E G then hold G");
    else
        printf("  ok   one-shot: C E G at 110 ms, G held until release\n");
}

// The firmware's wiring: ChordPlayer emits through chordfx. Random playing,
// strum and arp, releases at random points; the MIDI stream must stay sane.
static ChordFx *g_fx;
static Log *g_log;
static uint8_t g_order;
static bool g_arp;
static void emitOn(uint8_t note, uint8_t vel, void *) {
    if (!g_arp)
        chordFxNoteOn(g_fx, note, vel, g_order++, g_log->now, logOn, g_log);
}
static void emitOff(uint8_t note, void *) {
    if (!g_arp)
        chordFxNoteOff(g_fx, note, logOff, g_log);
}

static void testFuzz() {
    printf("Player + effects fuzz\n");
    ChordFx fx;
    Log l;
    memset(&l, 0, sizeof l);
    chordFxInit(&fx);
    g_fx = &fx;
    g_log = &l;
    ChordPlayer p;
    chordPlayerInit(&p);
    ChordVoicerConfig cfg;
    chordVoicerDefaults(&cfg);
    cfg.anchored = 1;
    uint32_t rng = 777;
    auto rnd = [&](uint32_t n) {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return rng % n;
    };
    bool sounding = false;
    long events = 0;
    for (int it = 0; it < 20000; it++) {
        const uint32_t r = rnd(10);
        if (!sounding && r < 4) { // attack
            g_arp = rnd(2);
            fx.strumMs = (uint8_t)(rnd(4) * 15);
            const uint8_t root = (uint8_t)(40 + rnd(40));
            cfg.anchor = root;
            g_order = 0;
            chordPlayerStart(&p, root, (ChordQuality)rnd(CQ_ALL_COUNT), 90, &cfg, emitOn, emitOff, 0);
            if (g_arp)
                chordFxArpStart(&fx, &p.sounding, (uint8_t)(1 + rnd(4)), (uint8_t)(1 + rnd(3)),
                                (uint16_t)(40 + rnd(200)), 0, 90, 1, l.now, logOn, logOff, &l);
            sounding = true;
        } else if (sounding && r < 3) { // new root while blowing
            const uint8_t root = (uint8_t)(40 + rnd(40));
            cfg.anchor = root;
            g_order = 0;
            chordPlayerStart(&p, root, (ChordQuality)rnd(CQ_ALL_COUNT), 90, &cfg, emitOn, emitOff, 0);
            if (g_arp)
                chordFxArpStart(&fx, &p.sounding, fx.arpMode, 2, fx.arpStepMs, 0, 90, 0, l.now, logOn, logOff, &l);
        } else if (sounding && r < 5) { // release
            chordPlayerStop(&p, emitOff, 0);
            if (g_arp)
                chordFxArpStop(&fx, logOff, &l);
            sounding = false;
        }
        runTo(&fx, &l, l.now + rnd(120));
        events++;
    }
    if (sounding) {
        chordPlayerStop(&p, emitOff, 0);
        if (g_arp)
            chordFxArpStop(&fx, logOff, &l);
    }
    runTo(&fx, &l, l.now + 500);
    char d[128];
    if (stuck(&l) || l.doubleOn || l.strayOff || l.ons != l.offs) {
        snprintf(d, sizeof d, "%d ons %d offs, %d stuck, %d double-on, %d stray off", l.ons, l.offs, stuck(&l),
                 l.doubleOn, l.strayOff);
        fail("fuzz", d);
    } else {
        printf("  ok   %ld random actions, %d notes: every on has one off, nothing hangs\n", events, l.ons);
    }
}

int main() {
    testPatterns();
    testStrum();
    testArpTiming();
    testFuzz();
    if (g_failures) {
        printf("\n%d check(s) FAILED.\n", g_failures);
        return 1;
    }
    printf("\nAll strum/arp checks passed.\n");
    return 0;
}
