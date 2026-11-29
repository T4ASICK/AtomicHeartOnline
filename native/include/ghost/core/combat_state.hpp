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
    Secateur,
    Kuzmich,
    Gromoverzhec,
    AK47Limbo,
    PMLimbo,
    KS23Limbo,
    RailgunLimbo,
    FatBoyLimbo,
    PashtetLimbo,
    ShvedLimbo,
    ZvezdochkaLimbo,
    KlushaDLC4,
    SecateurDLC4
};
inline constexpr unsigned max_weapon_id = static_cast<unsigned>(WeaponId::SecateurDLC4);
// Cosmetic variants keep distinct wire IDs and measured grips, while sharing
// their family's posture, recoil and hand constraints.
inline constexpr unsigned weapon_family(unsigned id)
{
    switch (static_cast<WeaponId>(id))
    {
    case WeaponId::Kuzmich: case WeaponId::KS23Limbo: return 3;
    case WeaponId::Gromoverzhec: case WeaponId::KlushaDLC4: return 14;
    case WeaponId::AK47Limbo: return 1;
    case WeaponId::PMLimbo: return 2;
    case WeaponId::RailgunLimbo: return 6;
    case WeaponId::FatBoyLimbo: return 7;
    case WeaponId::PashtetLimbo: return 8;
    case WeaponId::ShvedLimbo: return 9;
    case WeaponId::ZvezdochkaLimbo: return 11;
    case WeaponId::SecateurDLC4: return 15;
    default: return id;
    }
}
// The two reference assemblies are about 2.85 m and 3.28 m long. Keep a
// similar third-person length for both and scale the grip along with the mesh.
inline constexpr float klusha_visual_scale = .6f;
inline constexpr float klusha_dlc4_visual_scale = .52f;
inline constexpr bool klusha_weapon(unsigned id)
{
    return id == static_cast<unsigned>(WeaponId::Klusha) ||
           id == static_cast<unsigned>(WeaponId::KlushaDLC4);
}
inline float weapon_visual_scale(unsigned id)
{
    if (id == static_cast<unsigned>(WeaponId::KlushaDLC4))
        return klusha_dlc4_visual_scale;
    return klusha_weapon(id) ? klusha_visual_scale : 1.0f;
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
    id = weapon_family(id);
    return (id >= 1 && id <= 7) || id == static_cast<unsigned>(WeaponId::Secateur);
}
inline bool melee_weapon(unsigned id)
{
    id = weapon_family(id);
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
    struct Class { std::string_view name; unsigned id; };
    // Exact equipped classes observed in the installed PAKs. Numeric UObject
    // instance suffixes are accepted; attacks, pickups and projectiles are not.
    constexpr Class classes[]{
        {"BP_AK47_C",1}, {"BP_PM_C",2}, {"BP_PM_DLC1_C",2},
        {"BP_ShotgunKS23_C",3}, {"BP_KS23_C",3}, {"BP_ShotgunKS23_DLC1_C",3},
        {"BP_Electro_C",4}, {"BP_Dominator_C",5}, {"BP_Railgun_C",6},
        {"BP_Krepysh_C",7}, {"BP_Pashtet_C",8}, {"BP_Shved_C",9},
        {"BP_Snejok_C",10}, {"BP_Zvezdochka_C",11}, {"BP_Zvezdochka_DLC1_C",11},
        {"BP_Lisa_C",12}, {"BP_Klusha_C",14}, {"BP_Plasmagun_C",15},
        {"BP_Kuzmich_C",16}, {"BP_Gromoverzhec_C",17},
        {"BP_AK47_Limbo_C",18}, {"BP_PM_Limbo_C",19},
        {"BP_ShotgunKS23_Limbo_C",20}, {"BP_Railgun_Limbo_C",21},
        {"BP_Krepysh_Limbo_C",22}, {"BP_Pashtet_Limbo_C",23},
        {"BP_Shved_Limbo_C",24}, {"BP_Zvezdochka_Limbo_C",25},
        {"BP_AK47_DLC4_C",1}, {"BP_PM_DLC4_C",2}, {"BP_ShotgunKS23_DLC4_C",3},
        {"BP_Gromoverzhec_DLC4_C",17}, {"BP_Klusha_DLC4_C",26},
        {"BP_Plasmagun_DLC4_C",27}, {"BP_NewtonEmptyHands_C",0}
    };
    for (const auto& entry : classes)
        if (weapon_instance(name,entry.name)) return entry.id;
    return name.empty() ? 0 : 13;
}
} // namespace ghost
