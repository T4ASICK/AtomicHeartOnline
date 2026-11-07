#pragma once
#include <array>
#include "ghost/animation/math.hpp"
#include "ghost/core/combat_state.hpp"

namespace ghost::gait
{
// Calibration describes P-3's wrists. Transport its palm contacts to the
// selected character's hand dimensions. Preserve contact points in weapon space.
inline CombatState character_grip(CombatState combat, const std::array<Vec3, 2>& source,
                                  const std::array<Vec3, 2>& target)
{
    if (!combat.calibrated)
        return combat;
    auto& g = combat.grip;
    const auto delta = [&](int side, int begin)
    {
        return rotate(Quat{g[begin], g[begin + 1], g[begin + 2], g[begin + 3]},
                      target[side] - source[side]);
    };
    const auto right = delta(1, 10), left = delta(0, 14);
    g[0] += right.x;
    g[1] += right.y;
    g[2] += right.z;
    g[7] += right.x - left.x;
    g[8] += right.y - left.y;
    g[9] += right.z - left.z;
    return combat;
}
inline CombatState scaled_weapon_grip(CombatState combat, const std::array<Vec3, 2>& palms,
                                      float scale)
{
    if (!combat.calibrated || scale == 1.0f)
        return combat;
    auto& g = combat.grip;
    const auto right = rotate(Quat{g[10], g[11], g[12], g[13]}, palms[1]);
    const auto left = rotate(Quat{g[14], g[15], g[16], g[17]}, palms[0]);
    const Vec3 offset{g[0], g[1], g[2]}, support{g[7], g[8], g[9]};
    const auto root = offset * scale + right * (1 - scale);
    const auto wrist = support * scale + (right - left) * (1 - scale);
    g[0] = root.x; g[1] = root.y; g[2] = root.z;
    g[7] = wrist.x; g[8] = wrist.y; g[9] = wrist.z;
    return combat;
}
} // namespace ghost::gait
