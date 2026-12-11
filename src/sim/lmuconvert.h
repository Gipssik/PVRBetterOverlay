#pragma once

// Le Mans Ultimate shared memory -> the game-agnostic snapshot. Pure: unit tested with synthetic data.

#include <string>

#include "sim/lmudata.h"
#include "sim/simdata.h"

namespace pd::sim {

// Fills everything but `connected`, `onTrack` and `version`, which depend on timing (see SimSource).
// Returns false when the data can't be used (no vehicles, inconsistent counts).
bool convertLmu(const lmu::ObjectOut& data, Snapshot& out);

// A fixed-size game string as UTF-8: the bytes up to the first NUL, trailing spaces trimmed. Valid UTF-8 is
// kept, anything else is read as Latin-1.
std::string gameString(const char* text, size_t size);

// Class positions (1-based, by overall place) for every car.
void assignClassPlaces(std::vector<Car>& cars);

}  // namespace pd::sim
