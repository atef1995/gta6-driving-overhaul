#pragma once

namespace drivingoverhaul {

// Holding one of the placement keys moves the placement once on the press, then
// keeps moving it after a second. The delay is what separates a single tap (a
// fine 1 cm nudge) from a hold (a quick slide to where you want it).
inline constexpr unsigned long long kHoldRepeatDelayMs = 1000;
inline constexpr unsigned long long kHoldRepeatIntervalMs = 60;

// HELD_MS is how long the key has been down, SINCE_LAST_MS how long since the
// last move the key caused.
inline bool holdRepeatDue(unsigned long long heldMs,
                          unsigned long long sinceLastMs) {
    return heldMs >= kHoldRepeatDelayMs &&
           sinceLastMs >= kHoldRepeatIntervalMs;
}

}  // namespace drivingoverhaul
