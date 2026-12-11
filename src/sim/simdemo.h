#pragma once

// Made-up but plausible race data: a multi-class endurance race seen from a GT3 in the middle of the field.
// Shown while arranging widgets without the game running, and used for previews and tests.

#include "sim/simdata.h"

namespace pd::sim {

// `t` (seconds) animates pedals, revs, gaps and the cars around the player; the same t gives the same data.
void makeDemo(double t, Snapshot& snapshot, Derived& derived);

}  // namespace pd::sim
