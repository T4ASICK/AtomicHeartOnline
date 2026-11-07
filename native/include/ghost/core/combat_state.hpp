#pragma once
#include <cstdint>
#include <array>
#include <algorithm>
#include <string_view>

namespace ghost
{
enum CombatFlag : unsigned
{
    Crouched = 1,
    Airborne = 2,
    Sprinting = 4,
    Aiming = 8,
    Firing = 16,
    Reloading = 32,
    Melee = 64,
    Casting = 128
};
enum class WeaponId : unsigned
{
    None,
    AK47,
    PM,
    KS23,
    Electro,
    Dominator,
    Railgun,
    FatBoy,
    Pashtet,
    Shved,
    Snowball,
    Zvezdochka,
    Fox,
    Unknown, // Keep the existing wire value 13 reserved for unsupported weapons.
    Klusha,
    Secateur
};
inline constexpr unsigned max_weapon_id = static_cast<unsigned>(WeaponId::Secateur);
// The imported Klusha reference assembly is 2.85 m long. Use a character-sized
// cosmetic assembly; grip transport keeps both hands on the scaled surfaces.
inline constexpr float klusha_visual_scale = .6f;
inline float weapon_visual_scale(unsigned id)
{
    return id == static_cast<unsigned>(WeaponId::Klusha) ? klusha_visual_scale : 1.0f;
}
struct CombatState
{
    unsigned weapon{}, flags{}, ability{};
    float pitch{};
    std::uint32_t shot{}, action{};
    bool calibrated{};
    std::array<float, 18> grip{};
};
inline bool firearm(unsigned id)
{
    return (id >= 1 && id <= 7) || id == static_cast<unsigned>(WeaponId::Secateur);
}
inline bool melee_weapon(unsigned id)
{
    return (id >= 8 && id <= 12) || id == static_cast<unsigned>(WeaponId::Klusha);
}
inline bool supported_weapon(unsigned id)
{
    return firearm(id) || melee_weapon(id);
}
inline bool weapon_instance(std::string_view name, std::string_view type)
{
    if (name == type)
        return true;
    if (!name.starts_with(type) || name.size() <= type.size() + 1 || name[type.size()] != '_')
        return false;
    name.remove_prefix(type.size() + 1);
    return std::all_of(name.begin(), name.end(), [](char c) { return c >= '0' && c <= '9'; });
}
inline unsigned weapon_id(std::string_view name)
{
    if (weapon_instance(name, "BP_AK47_C"))
        return 1;
    if (weapon_instance(name, "BP_PM_C") || weapon_instance(name, "BP_PM_DLC1_C"))
        return 2;
    if (weapon_instance(name, "BP_ShotgunKS23_C") || weapon_instance(name, "BP_KS23_C") ||
        weapon_instance(name, "BP_ShotgunKS23_DLC1_C"))
        return 3;
    if (weapon_instance(name, "BP_Electro_C"))
        return 4;
    if (weapon_instance(name, "BP_Dominator_C"))
        return 5;
    if (weapon_instance(name, "BP_Railgun_C"))
        return 6;
    if (weapon_instance(name, "BP_Krepysh_C"))
        return 7;
    if (weapon_instance(name, "BP_Pashtet_C"))
        return 8;
    if (weapon_instance(name, "BP_Shved_C"))
        return 9;
    if (weapon_instance(name, "BP_Snejok_C"))
        return 10;
    if (weapon_instance(name, "BP_Zvezdochka_C") || weapon_instance(name, "BP_Zvezdochka_DLC1_C"))
        return 11;
    if (weapon_instance(name, "BP_Lisa_C"))
        return 12;
    if (weapon_instance(name, "BP_Klusha_C"))
        return static_cast<unsigned>(WeaponId::Klusha);
    if (weapon_instance(name, "BP_Plasmagun_C"))
        return static_cast<unsigned>(WeaponId::Secateur);
    return name.empty() ? 0 : 13;
}
} // namespace ghost
