#pragma once

// No Hyprland include: tests/ builds it alone.

#include <chrono>
#include <cstdint>
#include <optional>

// The rate limit of "what is behind this glass changed": so many a second, and the last change of
// a burst still lands, at heldUntil().
class CResampleGate {
  public:
    using Time = std::chrono::steady_clock::time_point;

    // A change at `now`: true to act on it, false when it is held back. fps <= 0: no limit.
    [[nodiscard]] bool pass(Time now, int64_t fps) {
        m_held.reset();
        if (fps > 0 && m_last) {
            const auto next = *m_last + std::chrono::nanoseconds(1'000'000'000 / fps);
            if (now < next) {
                m_held = next;
                return false;
            }
        }
        m_last = now;
        return true;
    }

    [[nodiscard]] const std::optional<Time>& heldUntil() const { return m_held; }
    void                                     dropHeld() { m_held.reset(); }

  private:
    std::optional<Time> m_last;
    std::optional<Time> m_held;
};
