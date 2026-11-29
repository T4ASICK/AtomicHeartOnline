#pragma once
#include <array>
#include <optional>
#include "ghost/animation/math.hpp"
#include "ghost/core/combat_state.hpp"

namespace ghost::gait
{
struct WeaponGrip
{
    Vec3 primary, support;
    Quat mesh, right, left;
};

// Contacts are in the assembled reference meshes, in centimeters. Kuzmich uses
// the pistol grip on Butt02 and the underside of Barrel01. Secateur uses the
// raised rear handle and the side grip. The melee contacts are shaft sections.
inline std::optional<WeaponGrip> cosmetic_weapon_grip(unsigned id)
{
    constexpr float diagonal = .70710678f;
    constexpr Quat gun_mesh{0, 0, -diagonal, diagonal};
    switch (static_cast<WeaponId>(id))
    {
    case WeaponId::Kuzmich:
        return WeaponGrip{{0, -.06f, -.53f}, {0, 35.79f, 3.41f}, gun_mesh,
                          {-.685f, -.119f, .020f, -.719f}, {-.938f, -.341f, -.033f, -.046f}};
    case WeaponId::Secateur:
    case WeaponId::SecateurDLC4:
        return WeaponGrip{{-.76f, -9.32f, 13.74f},
                          id == static_cast<unsigned>(WeaponId::Secateur) ?
                              Vec3{10.45f, 15.41f, -6.09f} : Vec3{9.63f, 15.51f, -5.42f},
                          gun_mesh, {.710f, -.002f, -.023f, .703f}, {.963f, .203f, -.065f, .165f}};
    case WeaponId::Klusha:
    case WeaponId::KlushaDLC4:
    {
        const auto hand = frame_rotation({1, 0, 0}, {0, 0, 1});
        return WeaponGrip{{0, 0, 6.18f}, {}, {0, 0, diagonal, diagonal}, hand, {}};
    }
    case WeaponId::Gromoverzhec:
        return WeaponGrip{{0, .10f, -16.0f}, {}, {.267f, .185f, .53f, -.783f},
                          {.389f, -.354f, -.176f, .832f}, {}};
    default:
        return {};
    }
}

inline CombatState fit_cosmetic_grip(CombatState combat, const WeaponGrip& grip,
                                     const std::array<Vec3, 2>& palms)
{
    const auto mesh = normalized(grip.mesh);
    const auto right = normalized(grip.right), left = normalized(grip.left);
    const auto scale = weapon_visual_scale(combat.weapon);
    const auto origin = rotate(right, palms[1]) - rotate(mesh, grip.primary * scale);
    const auto support = origin + rotate(mesh, grip.support * scale) - rotate(left, palms[0]);
    combat.calibrated = true;
    combat.grip = {origin.x, origin.y, origin.z, mesh.x, mesh.y, mesh.z, mesh.w,
                   support.x, support.y, support.z, right.x, right.y, right.z, right.w,
                   left.x, left.y, left.z, left.w};
    return combat;
}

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
