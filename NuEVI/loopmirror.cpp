#include "loopmirror.h"

// The rules below follow raspi-vital src/headless/looper.h command by command
// (tap, doubleAfterTap, doubleAlone, holdAfterTap, holdAlone, cancelTap) and
// its undo stack (startPass, finishPass, popLayer, discardProvisional).

#define TOP_FLASH_MS 120
#define UNDO_FLICKER_MS 360
#define UNDO_FLICKER_STEP_MS 60
#define STOPPED_BLINK_PERIOD_MS 1000
#define STOPPED_BLINK_MS 120

void loopMirrorInit(LoopMirror *m) {
    m->state = LOOPM_EMPTY;
    m->recStartMs = 0;
    m->lenMs = 0;
    m->topMs = 0;
    m->provActive = false;
    m->provPre = LOOPM_EMPTY;
    m->provAtMs = 0;
    m->undoAtMs = 0;
    m->layers = 0;
    m->depth = 0;
    m->dubbing = false;
    m->volStep = 0;
}

static void reset(LoopMirror *m) {
    m->state = LOOPM_EMPTY;
    m->lenMs = 0;
    m->layers = 0;
    m->dubbing = false;
    m->volStep = 0;
}

static void closeLoop(LoopMirror *m, uint32_t closeMs) {
    const uint32_t len = closeMs - m->recStartMs;
    if (len < LOOPM_MIN_MS) {
        reset(m);
        return;
    }
    m->lenMs = len;
    m->topMs = closeMs;
    m->state = LOOPM_PLAYING;
    m->layers = 0;
    m->dubbing = false;
    const uint32_t pool = LOOPM_UNDO_MS > LOOPM_MAX_MS ? LOOPM_UNDO_MS : LOOPM_MAX_MS;
    const uint32_t d = pool / len;
    m->depth = (uint8_t)(d > LOOPM_MAX_LAYERS ? LOOPM_MAX_LAYERS : d);
}

static void startPass(LoopMirror *m) {
    if (m->layers >= m->depth && m->layers)
        m->layers--; // the oldest stays in the loop for good
    m->dubbing = true;
    m->state = LOOPM_OVERDUBBING;
}

static void finishPass(LoopMirror *m) {
    if (m->dubbing) {
        m->layers++;
        m->dubbing = false;
    }
}

static void stop(LoopMirror *m) {
    finishPass(m);
    m->state = m->lenMs ? LOOPM_STOPPED : LOOPM_EMPTY;
}

// Undo: the newest layer; with none left, the recording - cleared.
static void popLayer(LoopMirror *m, uint32_t nowMs) {
    if (!m->layers) {
        reset(m);
        return;
    }
    m->layers--;
    m->undoAtMs = nowMs ? nowMs : 1;
}

static void discardProvisional(LoopMirror *m) {
    if (m->dubbing)
        m->dubbing = false;
    else if (m->layers)
        m->layers--;
}

static void tap(LoopMirror *m, uint32_t nowMs) {
    m->provActive = true;
    m->provPre = m->state;
    m->provAtMs = nowMs;
    switch (m->state) {
    case LOOPM_EMPTY:
        m->lenMs = 0;
        m->layers = 0;
        m->dubbing = false;
        m->recStartMs = nowMs;
        m->state = LOOPM_RECORDING;
        break;
    case LOOPM_RECORDING:
        closeLoop(m, nowMs);
        break;
    case LOOPM_PLAYING:
        startPass(m);
        break;
    case LOOPM_OVERDUBBING:
        finishPass(m);
        m->state = LOOPM_PLAYING;
        break;
    case LOOPM_STOPPED:
        m->topMs = nowMs; // plays from the top
        m->state = LOOPM_PLAYING;
        break;
    }
}

void loopMirrorCommand(LoopMirror *m, uint8_t cmd, uint32_t nowMs) {
    loopMirrorService(m, nowMs);
    const bool prov = m->provActive && (nowMs - m->provAtMs) <= LOOPM_PROV_MS;
    switch (cmd) {
    case LOOPM_TAP:
        tap(m, nowMs);
        return;
    case LOOPM_DOUBLE:
        if (prov && m->provPre == LOOPM_EMPTY) {
            reset(m); // never mind the recording
        } else if (prov) {
            if (m->provPre == LOOPM_PLAYING)
                discardProvisional(m);
            stop(m);
        } else {
            if (m->state == LOOPM_RECORDING)
                closeLoop(m, nowMs);
            if (m->state != LOOPM_EMPTY)
                stop(m);
        }
        break;
    case LOOPM_HOLD:
        if (prov) {
            switch (m->provPre) {
            case LOOPM_PLAYING: // the TAP started an overdub: dropped, then undo
                discardProvisional(m);
                m->state = LOOPM_PLAYING;
                popLayer(m, nowMs);
                break;
            case LOOPM_OVERDUBBING: // the TAP ended an overdub: undo it
                finishPass(m);
                m->state = LOOPM_PLAYING;
                popLayer(m, nowMs);
                break;
            default: // EMPTY, RECORDING, STOPPED
                reset(m);
                break;
            }
        } else {
            switch (m->state) {
            case LOOPM_PLAYING:
                popLayer(m, nowMs);
                break;
            case LOOPM_OVERDUBBING:
                finishPass(m);
                m->state = LOOPM_PLAYING;
                popLayer(m, nowMs);
                break;
            case LOOPM_EMPTY:
                break;
            default: // STOPPED, RECORDING
                reset(m);
                break;
            }
        }
        break;
    case LOOPM_CANCEL:
        if (prov) {
            switch (m->provPre) {
            case LOOPM_EMPTY:
                reset(m);
                break;
            case LOOPM_RECORDING:
                // Reopen: recording carries on from where it began. (A TAP
                // that found the take too short already emptied it.)
                if (m->state == LOOPM_PLAYING) {
                    m->lenMs = 0;
                    m->layers = 0;
                    m->state = LOOPM_RECORDING;
                    if ((nowMs - m->recStartMs) >= LOOPM_MAX_MS) { // full already: closes again now
                        closeLoop(m, m->recStartMs + LOOPM_MAX_MS);
                        m->topMs = nowMs;
                    }
                }
                break;
            case LOOPM_PLAYING:
                discardProvisional(m);
                m->state = LOOPM_PLAYING;
                break;
            case LOOPM_OVERDUBBING: // carry on with the same pass
                if (!m->dubbing && m->layers) {
                    m->layers--;
                    m->dubbing = true;
                }
                m->dubbing = true;
                m->state = LOOPM_OVERDUBBING;
                break;
            default: // STOPPED: back as it was
                m->state = m->provPre;
                break;
            }
        }
        break;
    default:
        return;
    }
    m->provActive = false;
}

void loopMirrorService(LoopMirror *m, uint32_t nowMs) {
    if (m->state == LOOPM_RECORDING && (nowMs - m->recStartMs) >= LOOPM_MAX_MS)
        closeLoop(m, m->recStartMs + LOOPM_MAX_MS);
}

uint8_t loopMirrorVolume(LoopMirror *m, int8_t dir) {
    int v = m->volStep + (dir > 0 ? 1 : -1);
    if (v < LOOPM_VOL_MIN_STEP)
        v = LOOPM_VOL_MIN_STEP;
    if (v > LOOPM_VOL_MAX_STEP)
        v = LOOPM_VOL_MAX_STEP;
    m->volStep = (int8_t)v;
    return v <= LOOPM_VOL_MIN_STEP ? 0 : (uint8_t)(100 + 6 * v);
}

uint32_t loopMirrorPhaseMs(const LoopMirror *m, uint32_t nowMs) {
    if (!m->lenMs)
        return 0;
    return (nowMs - m->topMs) % m->lenMs;
}

int8_t loopMirrorLight(const LoopMirror *m, uint32_t nowMs) {
    if (m->undoAtMs && (nowMs - m->undoAtMs) < UNDO_FLICKER_MS &&
        (m->state == LOOPM_PLAYING || m->state == LOOPM_OVERDUBBING))
        return (((nowMs - m->undoAtMs) / UNDO_FLICKER_STEP_MS) & 1) ? 0 : 2;
    switch (m->state) {
    case LOOPM_RECORDING:
        return 2;
    case LOOPM_OVERDUBBING:
        return loopMirrorPhaseMs(m, nowMs) < TOP_FLASH_MS ? 0 : 2;
    case LOOPM_PLAYING:
        return loopMirrorPhaseMs(m, nowMs) < TOP_FLASH_MS ? 2 : 1;
    case LOOPM_STOPPED:
        return ((nowMs - m->topMs) % STOPPED_BLINK_PERIOD_MS) < STOPPED_BLINK_MS ? 1 : 0;
    default:
        return -1;
    }
}
