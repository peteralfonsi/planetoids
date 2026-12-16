#pragma once
#include <array>
#include <chrono>

namespace profile {
// Charge each interval to the innermost scope. In particular, a displacement
// search called from density sorting should not be counted twice.
enum Phase { Other, Shuffle, Density, Surface, Sort, Displace, Powder, Sources, Transport, Owners, Field, Schedule, Conduction, Phases, Count };
inline std::array<double, Count> milliseconds{};
inline Phase active = Other;
using Clock = std::chrono::steady_clock;
inline Clock::time_point last;
inline void change(Phase next) {
    const auto now = Clock::now();
    milliseconds[active] += std::chrono::duration<double, std::milli>(now - last).count();
    last = now;
    active = next;
}
struct Scope {
    Phase previous = active;
    explicit Scope(Phase phase) { change(phase); }
    ~Scope() { change(previous); }
};
}
