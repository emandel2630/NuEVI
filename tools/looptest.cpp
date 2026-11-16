// Host test for NuEVI/loopmirror: the EWI's copy of the synth looper state.
//   make -C tools run

#include <cstdio>

#include "../NuEVI/loopmirror.h"

static int fails = 0;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);   \
            ++fails;                                                      \
        }                                                                 \
    } while (0)

static LoopMirror fresh() {
    LoopMirror m;
    loopMirrorInit(&m);
    return m;
}

int main() {
    // The pedal cycle: record, close, overdub, play, double-tap stop, tap
    // plays from the top, double-tap stop, hold clears.
    {
        LoopMirror m = fresh();
        CHECK(loopMirrorLight(&m, 0) == -1);
        loopMirrorCommand(&m, LOOPM_TAP, 1000);
        CHECK(m.state == LOOPM_RECORDING);
        CHECK(loopMirrorLight(&m, 1500) == 2);
        loopMirrorCommand(&m, LOOPM_TAP, 5000);
        CHECK(m.state == LOOPM_PLAYING && m.lenMs == 4000);
        CHECK(loopMirrorLight(&m, 5050) == 2);  // top of the pass
        CHECK(loopMirrorLight(&m, 6000) == 1);  // dim between
        CHECK(loopMirrorLight(&m, 9010) == 2);  // next top, 4 s later
        CHECK(loopMirrorPhaseMs(&m, 10000) == 1000);
        loopMirrorCommand(&m, LOOPM_TAP, 12000);
        CHECK(m.state == LOOPM_OVERDUBBING);
        CHECK(loopMirrorLight(&m, 13050) == 0); // dark at the top (13000)
        CHECK(loopMirrorLight(&m, 14000) == 2);
        loopMirrorCommand(&m, LOOPM_TAP, 15000);
        CHECK(m.state == LOOPM_PLAYING);
        loopMirrorCommand(&m, LOOPM_DOUBLE, 15300); // within 400 ms: the EWI sends DOUBLE
        CHECK(m.state == LOOPM_STOPPED && m.lenMs == 4000);
        loopMirrorCommand(&m, LOOPM_TAP, 20000);
        CHECK(m.state == LOOPM_PLAYING && loopMirrorPhaseMs(&m, 20500) == 500);
        loopMirrorCommand(&m, LOOPM_DOUBLE, 20200);
        CHECK(m.state == LOOPM_STOPPED);
        loopMirrorCommand(&m, LOOPM_HOLD, 30000);
        CHECK(m.state == LOOPM_EMPTY && m.lenMs == 0);
        CHECK(loopMirrorLight(&m, 30001) == -1);
    }
    // A double press right away is a stray press, not a loop.
    {
        LoopMirror m = fresh();
        loopMirrorCommand(&m, LOOPM_TAP, 1000);
        loopMirrorCommand(&m, LOOPM_DOUBLE, 1200);
        CHECK(m.state == LOOPM_EMPTY);
    }
    // Recording past the limit closes the loop by itself.
    {
        LoopMirror m = fresh();
        loopMirrorCommand(&m, LOOPM_TAP, 1000);
        loopMirrorService(&m, 1000 + LOOPM_MAX_MS + 5);
        CHECK(m.state == LOOPM_PLAYING && m.lenMs == LOOPM_MAX_MS);
        CHECK(loopMirrorPhaseMs(&m, 1000 + LOOPM_MAX_MS + 5) == 5);
    }
    // Undo is a stack: each hold removes the newest layer; with none left
    // the loop is cleared.
    {
        LoopMirror m = fresh();
        loopMirrorCommand(&m, LOOPM_TAP, 0);
        loopMirrorCommand(&m, LOOPM_TAP, 3000); // 3 s loop
        CHECK(m.depth == 32);                    // 240 s pool / 3 s, capped at 32
        uint32_t t = 10000;
        for (int i = 0; i < 3; i++, t += 10000) { // three overdubs
            loopMirrorCommand(&m, LOOPM_TAP, t);
            loopMirrorCommand(&m, LOOPM_TAP, t + 3000);
        }
        CHECK(m.state == LOOPM_PLAYING && m.layers == 3);
        loopMirrorCommand(&m, LOOPM_HOLD, t); // TAP long ago: hold alone
        CHECK(m.state == LOOPM_PLAYING && m.layers == 2 && m.undoAtMs == t);
        CHECK(loopMirrorLight(&m, t + 10) == 2 && loopMirrorLight(&m, t + 70) == 0);
        // Tap starts an overdub, hold 0.6 s later: that one dropped, one more undone.
        loopMirrorCommand(&m, LOOPM_TAP, t + 10000);
        CHECK(m.state == LOOPM_OVERDUBBING);
        loopMirrorCommand(&m, LOOPM_HOLD, t + 10600);
        CHECK(m.state == LOOPM_PLAYING && m.layers == 1);
        loopMirrorCommand(&m, LOOPM_HOLD, t + 20000);
        CHECK(m.state == LOOPM_PLAYING && m.layers == 0);
        loopMirrorCommand(&m, LOOPM_HOLD, t + 30000); // nothing left but the recording
        CHECK(m.state == LOOPM_EMPTY);
    }
    // A long loop has a shallow stack; older layers stay for good.
    {
        LoopMirror m = fresh();
        loopMirrorCommand(&m, LOOPM_TAP, 0);
        loopMirrorCommand(&m, LOOPM_TAP, 50000); // 50 s: 240/50 = 4 undoable
        CHECK(m.depth == 4);
        uint32_t t = 60000;
        for (int i = 0; i < 6; i++, t += 2000) {
            loopMirrorCommand(&m, LOOPM_TAP, t);
            loopMirrorCommand(&m, LOOPM_TAP, t + 1000);
        }
        CHECK(m.layers == 4);
    }
    // Volume: 3 dB steps, 100 = 0 dB, clamped; back to 0 dB on clear.
    {
        LoopMirror m = fresh();
        CHECK(loopMirrorVolume(&m, 1) == 106);
        CHECK(loopMirrorVolume(&m, 1) == 112);
        CHECK(loopMirrorVolume(&m, 1) == 112); // +6 dB is the top
        for (int i = 0; i < 13; i++) // +6 dB down to silent
            loopMirrorVolume(&m, -1);
        CHECK(m.volStep == LOOPM_VOL_MIN_STEP && loopMirrorVolume(&m, -1) == 0); // silent
        CHECK(loopMirrorVolume(&m, 1) == 100 - 60);
        loopMirrorCommand(&m, LOOPM_TAP, 1000);
        CHECK(m.volStep == -10); // recording keeps it
        loopMirrorCommand(&m, LOOPM_TAP, 3000);
        loopMirrorCommand(&m, LOOPM_DOUBLE, 3200);
        loopMirrorCommand(&m, LOOPM_HOLD, 9000); // clear
        CHECK(m.state == LOOPM_EMPTY && m.volStep == 0);
    }
    // Cancel takes back each kind of TAP.
    {
        LoopMirror m = fresh();
        loopMirrorCommand(&m, LOOPM_TAP, 100);
        loopMirrorCommand(&m, LOOPM_CANCEL, 140);
        CHECK(m.state == LOOPM_EMPTY);

        loopMirrorCommand(&m, LOOPM_TAP, 1000);
        loopMirrorCommand(&m, LOOPM_TAP, 3000); // close...
        loopMirrorCommand(&m, LOOPM_CANCEL, 3040); // ...no: still recording
        CHECK(m.state == LOOPM_RECORDING && m.recStartMs == 1000);
        loopMirrorCommand(&m, LOOPM_TAP, 5000);
        CHECK(m.state == LOOPM_PLAYING && m.lenMs == 4000);

        loopMirrorCommand(&m, LOOPM_TAP, 7000);
        loopMirrorCommand(&m, LOOPM_CANCEL, 7030);
        CHECK(m.state == LOOPM_PLAYING);
        // A late CANCEL (TAP no longer provisional) does nothing.
        loopMirrorCommand(&m, LOOPM_TAP, 8000);
        loopMirrorCommand(&m, LOOPM_CANCEL, 8000 + LOOPM_PROV_MS + 1);
        CHECK(m.state == LOOPM_OVERDUBBING);
    }
    std::printf(fails ? "looptest: %d FAILED\n" : "looptest: all passed\n", fails);
    return fails ? 1 : 0;
}
