#pragma once
#include <chrono>

namespace WiimoteLifecycle
{
// Reader-thread state for one connection. A successful ID read is not proof
// that the subsequent mode writes reached the remote. Only retry discovery;
// the normal ID handler decides whether the unit is still inactive.
class MotionPlusRecovery
{
    using Clock = std::chrono::steady_clock;
    Clock::time_point next{};
    unsigned retries{};
public:
    bool Poll(Clock::time_point now, bool detected, bool active, Clock::time_point settlingUntil)
    {
        if (!detected || active)
        {
            *this = {};
            return false;
        }
        // Allow startup, extension changes and report-mode restoration to finish.
        if (next == Clock::time_point{})
            next = now + std::chrono::seconds(1);
        if (retries >= 3 || now < next || now < settlingUntil)
            return false;
        next = now + std::chrono::seconds(2);
        ++retries;
        return true;
    }
};
}
