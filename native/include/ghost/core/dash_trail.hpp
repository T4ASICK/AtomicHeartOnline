#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include "ghost/core/state.hpp"

namespace ghost
{
// AHG3 already carries Dodge as Casting + cosmetic ability 7. Sprint alone is
// deliberately insufficient: the afterimages belong to the short Shift dodge.
inline bool dash_active(const CombatState& state)
{
    return (state.flags & Casting) && state.ability == 7;
}

class DashTrail
{
    std::optional<double> previous;
    Vec3 previous_position{}, last_capture{};
    double started{}, captured_at{};
    bool was_dashing{}, captured{};
    std::size_t cursor{};

public:
    static constexpr std::size_t capacity = 4;
    static constexpr double lifetime = .32;
    static constexpr double interval = .055;
    struct Snapshot
    {
        double born = -1;
        Vec3 position;
    };
    std::array<Snapshot, capacity> snapshots{};

    void clear()
    {
        *this = {};
    }
    float opacity(std::size_t index, double now) const
    {
        const auto born = snapshots[index].born;
        if (born < 0 || now < born || now - born >= lifetime)
            return 0;
        const float remaining = 1 - static_cast<float>((now - born) / lifetime);
        return .46f * remaining * remaining;
    }
    static Vec3 color(std::size_t index)
    {
        constexpr std::array<Vec3, capacity> colors{Vec3{.12f, .95f, .85f}, Vec3{.12f, .65f, 1},
                                                    Vec3{.18f, 1, .65f}, Vec3{.2f, .8f, 1}};
        return colors[index % capacity];
    }
    std::optional<std::size_t> update(Vec3 position, const CombatState& combat, double now)
    {
        const bool dashing = dash_active(combat);
        const bool discontinuity = previous && (now < *previous || now - *previous > .25 ||
                                                length(position - previous_position) > 1000);
        if (discontinuity || !std::isfinite(now) || !std::isfinite(length(position)))
        {
            clear();
            if (!std::isfinite(now) || !std::isfinite(length(position)))
                return {};
            // A teleport or resumed stale sample is not a new dodge.
            was_dashing = dashing;
        }
        const bool moving = previous && length(position - previous_position) > .5f;
        if (dashing && !was_dashing)
        {
            started = now;
            captured = false;
        }
        previous = now;
        previous_position = position;
        was_dashing = dashing;
        if (!dashing || now - started > .45 || !moving ||
            (captured && (now - captured_at < interval || length(position - last_capture) < 18)))
            return {};
        const auto slot = cursor++ % capacity;
        snapshots[slot] = {now, position};
        captured_at = now;
        last_capture = position;
        captured = true;
        return slot;
    }
};
} // namespace ghost
