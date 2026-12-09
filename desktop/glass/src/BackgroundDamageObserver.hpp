#pragma once

#include <chrono>

// Watches surface commits: the only sign that something behind a glass drew (a playing video).
namespace BackgroundDamageObserver {

// Starts or stops it, as layers:enabled and windows:live_resample say. Cheap: called every frame.
void refresh();
void disable();

// Glass whose mark is held back by its live_resample_fps gets it at the deadline. One timer, armed
// for the earliest.
void deferResample(std::chrono::steady_clock::time_point deadline);

} // namespace BackgroundDamageObserver
