#pragma once
#include <algorithm>

namespace ghost
{
// Per-visual cooldown: transient Unreal failures must not hide a connected peer
// forever, and a persistent asset error must not respawn its actor every frame.
class RetryBackoff
{
    double next_attempt{};
    double delay = 0.5;

public:
    bool ready(double now) const
    {
        return now >= next_attempt;
    }
    void failed(double now)
    {
        next_attempt = now + delay;
        delay = std::min(delay * 2.0, 8.0);
    }
    void reset()
    {
        next_attempt = 0;
        delay = 0.5;
    }
};
} // namespace ghost
