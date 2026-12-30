// QuadWarp -- "the pointer is fighting the magnet" state machine.
//
// While a point is dragged, magnetic corners can hold it at a fixed spot while the
// pointer keeps aiming somewhere else, a few pixels away. The point stops following the
// mouse and the only way out is the toolbar, which is a bad place to look mid-drag.
//
// Holding still is not fighting, though: after an imprecise click most people pause with
// the button down. So two things have to be true at once before the magnet lets go:
//
//   * the pointer stayed away from the spot the magnet is holding (it is aiming elsewhere)
//   * the pointer kept moving the whole time (a hand that is trying, not a hand at rest)
//
// ...for a while. Then the magnet gives up for the rest of that drag, and only for that
// drag: the next one starts with the magnet armed again.
//
// All three front ends and the tests share this one definition, so the behaviour cannot
// drift apart between them.
#pragma once
#include <cmath>

struct QwSnapFight {
    double need    = 0.45;   // seconds of fighting before the magnet lets go
    float  minOff  = 4.f;    // screen px: closer than this the pointer is aimed at the corner
    float  minMove = 4.f;    // screen px the pointer must have travelled meanwhile
    double since   = -1.0;   // when the current stretch began, < 0 = none
    float  x = 0, y = 0;     // pointer where it began
    bool   released = false;

    void reset() { since = -1.0; released = false; }

    // Feed one drag event. `held` says the magnet moved the point this time, `off` is how
    // far it pulled it (screen px) and (px, py) is the pointer. Returns true on the one
    // event where it gives up; `released` then stays set until reset().
    bool update(bool held, float off, float px, float py, double now) {
        if (!held || off < minOff) {   // the point is following the pointer: nothing to fight
            since = -1.0;
            return false;
        }
        if (since < 0) {               // start the clock, but never release on the first event
            since = now;
            x = px;
            y = py;
            return false;
        }
        if (now - since < need) return false;
        if (std::hypot(px - x, py - y) < minMove) return false;   // parked, not fighting
        released = true;
        since = -1.0;
        return true;
    }
};
