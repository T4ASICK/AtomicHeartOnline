#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include "ghost/core/combat_state.hpp"

namespace ghost
{
enum class WeaponSurface { Original, Opaque, Textured, MatteMetal };

inline constexpr WeaponSurface weapon_surface(unsigned id, std::wstring_view base,
                                             unsigned blend_mode, bool instance)
{
    if (base == L"M_Metal_Chrome")
        return WeaponSurface::MatteMetal;
    // UE4 orders opaque and masked before the translucent blend modes.
    if (id == static_cast<unsigned>(WeaponId::Dominator) || blend_mode > 1 ||
        base == L"M_Klusha_PolimerIndicator")
        return WeaponSurface::Opaque;
    // These masters contain first-person vertex and pixel-depth effects.
    if (base == L"M_Skeletal_Simple" || base == L"M_Outdated_PropsSkelet")
        return instance ? WeaponSurface::Textured : WeaponSurface::Opaque;
    return WeaponSurface::Original;
}

// Fixed cosmetic-only assets observed in the installed normal-weapon Blueprint
// imports. Evidence: local/combat-weapon-imports.json and
// local/combat-weapon-mesh-skeletons.json. No gameplay classes or supplied paths.
// Import presence does not establish upgraded appearance or grip transforms.
struct WeaponMesh
{
    std::wstring_view mesh, skeleton;
    // False for the first/base piece and independently attached magazines.
    // A false follower remains in reference pose; its attachment is separate.
    bool follow_base_pose;
    // Independent pieces use this bone's component-space frame on the base.
    // Never copy master pose across different reference frames/bone sets.
    std::wstring_view attachment_bone{};
};
struct WeaponAssets
{
    std::uint8_t id;
    std::string_view name;
    std::span<const WeaponMesh> meshes; // First element is always the base.
};

inline constexpr std::array<WeaponMesh, 5> weapon_meshes_ak47{{
    {L"/Game/Development/Weapons/AK-47/SK_AK47_Base.SK_AK47_Base",
     L"/Game/Development/Weapons/AK-47/SKEL_AK47_02.SKEL_AK47_02", false},
    {L"/Game/Development/Weapons/AK-47/SK_AK47_Barrel_1.SK_AK47_Barrel_1",
     L"/Game/Development/Weapons/AK-47/SKEL_AK47_02.SKEL_AK47_02", true},
    {L"/Game/Development/Weapons/AK-47/SK_AK47_Magazine_1.SK_AK47_Magazine_1",
     L"/Game/Development/Weapons/AK-47/SKEL_AK47_02.SKEL_AK47_02", false, L"mag_jnt"},
    {L"/Game/Development/Weapons/AK-47/SK_AK47_Receiver_1.SK_AK47_Receiver_1",
     L"/Game/Development/Weapons/AK-47/SKEL_AK47_02.SKEL_AK47_02", true},
    {L"/Game/Development/Weapons/AK-47/SK_AK47_Stock_1.SK_AK47_Stock_1",
     L"/Game/Development/Weapons/AK-47/SKEL_AK47_02.SKEL_AK47_02", true},
}};

inline constexpr std::array<WeaponMesh, 3> weapon_meshes_pm{{
    {L"/Game/Development/Weapons/PM/SK_PM_Base0.SK_PM_Base0",
     L"/Game/Development/Weapons/PM/SKEL_PM.SKEL_PM", false},
    {L"/Game/Development/Weapons/PM/SK_PM_BaseReceiver.SK_PM_BaseReceiver",
     L"/Game/Development/Weapons/PM/SKEL_PM.SKEL_PM", true},
    {L"/Game/Development/Weapons/PM/SK_PM_Mag.SK_PM_Mag",
     L"/Game/Development/Weapons/PM/SKEL_PM_Mag.SKEL_PM_Mag", false, L"mag_jnt"},
}};

inline constexpr std::array<WeaponMesh, 5> weapon_meshes_ks23{{
    {L"/Game/Development/Weapons/Shotgun/SK_ShotgunKS23_Base.SK_ShotgunKS23_Base",
     L"/Game/Development/Weapons/Shotgun/SKEL_ShotgunKS23.SKEL_ShotgunKS23", false},
    {L"/Game/Development/Weapons/Shotgun/SK_ShotgunKS23_Barrel_v1.SK_ShotgunKS23_Barrel_v1",
     L"/Game/Development/Weapons/Shotgun/SKEL_ShotgunKS23.SKEL_ShotgunKS23", true},
    {L"/Game/Development/Weapons/Shotgun/SK_ShotgunKS23_Forestock.SK_ShotgunKS23_Forestock",
     L"/Game/Development/Weapons/Shotgun/SKEL_ShotgunKS23.SKEL_ShotgunKS23", true},
    {L"/Game/Development/Weapons/Shotgun/SK_ShotgunKS23_Handle_01.SK_ShotgunKS23_Handle_01",
     L"/Game/Development/Weapons/Shotgun/SKEL_ShotgunKS23.SKEL_ShotgunKS23", true},
    {L"/Game/Development/Weapons/Shotgun/SK_ShotgunKS23_Reciever_01.SK_ShotgunKS23_Reciever_01",
     L"/Game/Development/Weapons/Shotgun/SKEL_ShotgunKS23.SKEL_ShotgunKS23", true},
}};

inline constexpr std::array<WeaponMesh, 3> weapon_meshes_electro{{
    {L"/Game/Development/Weapons/Electro/SK_Electro.SK_Electro",
     L"/Game/Development/Weapons/Electro/SKEL_Electro.SKEL_Electro", false},
    {L"/Game/Development/Weapons/Electro/SK_Electro_Barrel01.SK_Electro_Barrel01",
     L"/Game/Development/Weapons/Electro/SKEL_Electro.SKEL_Electro", true},
    {L"/Game/Development/Weapons/Electro/SK_Electro_BarrelEnd03.SK_Electro_BarrelEnd03",
     L"/Game/Development/Weapons/Electro/SKEL_Electro.SKEL_Electro", true},
}};

inline constexpr std::array<WeaponMesh, 1> weapon_meshes_dominator{{
    {L"/Game/Development/Weapons/Dominator/SK_Dominator_Base.SK_Dominator_Base",
     L"/Game/Development/Weapons/Dominator/SKEL_Dominator.SKEL_Dominator", false},
}};

inline constexpr std::array<WeaponMesh, 3> weapon_meshes_railgun{{
    {L"/Game/Development/Weapons/Railgun/SK_Railgun_Base.SK_Railgun_Base",
     L"/Game/Development/Weapons/Railgun/SKEL_Railgun.SKEL_Railgun", false},
    {L"/Game/Development/Weapons/Railgun/SK_Railgun_Barrel_Short.SK_Railgun_Barrel_Short",
     L"/Game/Development/Weapons/Railgun/SKEL_Railgun.SKEL_Railgun", true},
    {L"/Game/Development/Weapons/Railgun/SK_Railgun_Reserve1.SK_Railgun_Reserve1",
     L"/Game/Development/Weapons/Railgun/SKEL_Railgun.SKEL_Railgun", true},
}};

inline constexpr std::array<WeaponMesh, 3> weapon_meshes_fatboy{{
    {L"/Game/Development/Weapons/Krepysh/SK_Krepysh_Base.SK_Krepysh_Base",
     L"/Game/Development/Weapons/Krepysh/SKEL_Krepysh.SKEL_Krepysh", false},
    {L"/Game/Development/Weapons/Krepysh/SK_Krepysh_Barrel_01.SK_Krepysh_Barrel_01",
     L"/Game/Development/Weapons/Krepysh/SKEL_Krepysh.SKEL_Krepysh", true},
    {L"/Game/Development/Weapons/Krepysh/SK_Krepysh_GripA.SK_Krepysh_GripA",
     L"/Game/Development/Weapons/Krepysh/SKEL_Krepysh.SKEL_Krepysh", true},
}};

inline constexpr std::array<WeaponMesh, 2> weapon_meshes_pashtet{{
    {L"/Game/Development/Weapons/Pashtet/SK_Pashtet.SK_Pashtet",
     L"/Game/Development/Weapons/Pashtet/SKEL_Pashtet.SKEL_Pashtet", false},
    {L"/Game/Development/Weapons/Pashtet/SK_Pashtet_BladeBase.SK_Pashtet_BladeBase",
     L"/Game/Development/Weapons/Pashtet/SKEL_Pashtet.SKEL_Pashtet", true},
}};

inline constexpr std::array<WeaponMesh, 1> weapon_meshes_shved{{
    {L"/Game/Development/Weapons/Shved/SK_Shved_Base.SK_Shved_Base",
     L"/Game/Development/Weapons/Shved/SK_Shved_Base_Skeleton.SK_Shved_Base_Skeleton", false},
}};

inline constexpr std::array<WeaponMesh, 2> weapon_meshes_snowball{{
    {L"/Game/Development/Weapons/Snejok/SK_Snejok_Base.SK_Snejok_Base",
     L"/Game/Development/Weapons/Snejok/SKEL_Snejok.SKEL_Snejok", false},
    {L"/Game/Development/Weapons/Snejok/SK_Snejok_Head01.SK_Snejok_Head01",
     L"/Game/Development/Weapons/Snejok/SKEL_Snejok.SKEL_Snejok", true},
}};

inline constexpr std::array<WeaponMesh, 1> weapon_meshes_zvezdochka{{
    {L"/Game/Development/Weapons/Zvezdochka/SK_ZvezdochkaBase.SK_ZvezdochkaBase",
     L"/Game/Development/Weapons/Zvezdochka/SKEL_Zvezdochka.SKEL_Zvezdochka", false},
}};

inline constexpr std::array<WeaponMesh, 2> weapon_meshes_fox{{
    {L"/Game/Development/Weapons/Lisa/SK_Lisa_HandleBase.SK_Lisa_HandleBase",
     L"/Game/Development/Weapons/Lisa/SKEL_Lisa.SKEL_Lisa", false},
    {L"/Game/Development/Weapons/Lisa/SK_Lisa_Blade01.SK_Lisa_Blade01",
     L"/Game/Development/Weapons/Lisa/SKEL_Lisa.SKEL_Lisa", true},
}};

inline constexpr std::array<WeaponMesh, 3> weapon_meshes_klusha{{
    {L"/Game/DLC/Core/Weapons/Melee/Klusha/SK_Klusha_Handle01.SK_Klusha_Handle01",
     L"/Game/Development/Weapons/Klusha/SKEL_Klusha.SKEL_Klusha", false},
    {L"/Game/DLC/Core/Weapons/Melee/Klusha/SK_Klusha_BladeBase.SK_Klusha_BladeBase",
     L"/Game/Development/Weapons/Klusha/SKEL_Klusha.SKEL_Klusha", true},
    {L"/Game/DLC/Core/Weapons/Melee/Klusha/SK_Klusha_BladeBase01.SK_Klusha_BladeBase01",
     L"/Game/Development/Weapons/Klusha/SKEL_Klusha.SKEL_Klusha", true},
}};

// All five pieces share the same reference frame and complete bone set,
// including the magazine. No extra magazine attachment transform is needed.
inline constexpr std::array<WeaponMesh, 5> weapon_meshes_secateur{{
    {L"/Game/DLC/Core/Weapons/Range/Plasmagun/Development/SK_Plasmagun_Base01.SK_Plasmagun_Base01",
     L"/Game/DLC/Core/Weapons/Range/Plasmagun/Development/SKEL_Plasmagun.SKEL_Plasmagun", false},
    {L"/Game/DLC/Core/Weapons/Range/Plasmagun/Development/SK_Plasmagun_Barrel01.SK_Plasmagun_Barrel01",
     L"/Game/DLC/Core/Weapons/Range/Plasmagun/Development/SKEL_Plasmagun.SKEL_Plasmagun", true},
    {L"/Game/DLC/Core/Weapons/Range/Plasmagun/Development/SK_Plasmagun_Cutter02.SK_Plasmagun_Cutter02",
     L"/Game/DLC/Core/Weapons/Range/Plasmagun/Development/SKEL_Plasmagun.SKEL_Plasmagun", true},
    {L"/Game/DLC/Core/Weapons/Range/Plasmagun/Development/SK_Plasmagun_Handle.SK_Plasmagun_Handle",
     L"/Game/DLC/Core/Weapons/Range/Plasmagun/Development/SKEL_Plasmagun.SKEL_Plasmagun", true},
    {L"/Game/DLC/Core/Weapons/Range/Plasmagun/Development/SK_Plasmagun_Magazine01.SK_Plasmagun_Magazine01",
     L"/Game/DLC/Core/Weapons/Range/Plasmagun/Development/SKEL_Plasmagun.SKEL_Plasmagun", true},
}};

// DLC2 bases for Railgun/Krepysh already contain the complete assembly.
// Some DLC4 pieces have different bind skeletons despite sharing a Skeleton
// asset; keep those in their own reference pose instead of copying master pose.
inline constexpr std::array<WeaponMesh, 4> weapon_meshes_kuzmich{{
    {L"/Game/DLC3/Development/WeaponAssets/Kuzmich/SK_Kuzmich_Base01.SK_Kuzmich_Base01",
     L"/Game/DLC3/Development/WeaponAssets/Kuzmich/SKEL_Kuzmich.SKEL_Kuzmich", false},
    {L"/Game/DLC3/Development/WeaponAssets/Kuzmich/SK_Kuzmich_Barrel01.SK_Kuzmich_Barrel01",
     L"/Game/DLC3/Development/WeaponAssets/Kuzmich/SKEL_Kuzmich.SKEL_Kuzmich", true},
    {L"/Game/DLC3/Development/WeaponAssets/Kuzmich/SK_Kuzmich_Butt02.SK_Kuzmich_Butt02",
     L"/Game/DLC3/Development/WeaponAssets/Kuzmich/SKEL_Kuzmich.SKEL_Kuzmich", true},
    {L"/Game/DLC3/Development/WeaponAssets/Kuzmich/SK_Kuzmich_Magazine01.SK_Kuzmich_Magazine01",
     L"/Game/DLC3/Development/WeaponAssets/Kuzmich/SKEL_Kuzmich.SKEL_Kuzmich", true},
}};

inline constexpr std::array<WeaponMesh, 3> weapon_meshes_gromoverzhec{{
    {L"/Game/DLC3/Development/WeaponAssets/Gromoverzec/SK_Gromoverzec_Base02.SK_Gromoverzec_Base02",
     L"/Game/DLC3/Development/WeaponAssets/Gromoverzec/SKEL_Gromoverzec.SKEL_Gromoverzec", false},
    {L"/Game/DLC3/Development/WeaponAssets/Gromoverzec/SK_Gromoverzec_Blade02.SK_Gromoverzec_Blade02",
     L"/Game/DLC3/Development/WeaponAssets/Gromoverzec/SKEL_Gromoverzec.SKEL_Gromoverzec", false},
    {L"/Game/DLC3/Development/WeaponAssets/Gromoverzec/SK_Gromoverzec_Grip02.SK_Gromoverzec_Grip02",
     L"/Game/DLC3/Development/WeaponAssets/Gromoverzec/SKEL_Gromoverzec.SKEL_Gromoverzec", false},
}};

inline constexpr std::array<WeaponMesh, 5> weapon_meshes_ak47_limbo{{
    {L"/Game/DLC2/Development/LimboWeapon/SkeletalMeshes/SK_AK_Limbo_Base.SK_AK_Limbo_Base",
     L"/Game/Development/Weapons/AK-47/SKEL_AK47_02.SKEL_AK47_02", false},
    {L"/Game/DLC2/Development/LimboWeapon/SkeletalMeshes/SK_AK_Limbo_Barrels01.SK_AK_Limbo_Barrels01",
     L"/Game/Development/Weapons/AK-47/SKEL_AK47_02.SKEL_AK47_02", true},
    {L"/Game/DLC2/Development/LimboWeapon/SkeletalMeshes/SK_AK_Limbo_Handle01.SK_AK_Limbo_Handle01",
     L"/Game/Development/Weapons/AK-47/SKEL_AK47_02.SKEL_AK47_02", true},
    {L"/Game/DLC2/Development/LimboWeapon/SkeletalMeshes/SK_AK_Limbo_Magazine.SK_AK_Limbo_Magazine",
     L"/Game/Development/Weapons/AK-47/SKEL_AK47_02.SKEL_AK47_02", false, L"mag_jnt"},
    {L"/Game/DLC2/Development/LimboWeapon/SkeletalMeshes/SK_AK_Limbo_Reciever01.SK_AK_Limbo_Reciever01",
     L"/Game/Development/Weapons/AK-47/SKEL_AK47_02.SKEL_AK47_02", true},
}};

inline constexpr std::array<WeaponMesh, 4> weapon_meshes_pm_limbo{{
    {L"/Game/DLC2/Development/LimboWeapon/SkeletalMeshes/SK_PM_Limbo_Base.SK_PM_Limbo_Base",
     L"/Game/Development/Weapons/PM/SKEL_PM.SKEL_PM", false},
    {L"/Game/DLC2/Development/LimboWeapon/SkeletalMeshes/SK_PM_Limbo_Barrel01.SK_PM_Limbo_Barrel01",
     L"/Game/Development/Weapons/PM/SKEL_PM.SKEL_PM", true},
    {L"/Game/DLC2/Development/LimboWeapon/SkeletalMeshes/SK_PM_Limbo_Magazine01.SK_PM_Limbo_Magazine01",
     L"/Game/Development/Weapons/PM/SKEL_PM_Mag.SKEL_PM_Mag", false, L"mag_jnt"},
    {L"/Game/DLC2/Development/LimboWeapon/SkeletalMeshes/SK_PM_Limbo_Reciever01.SK_PM_Limbo_Reciever01",
     L"/Game/Development/Weapons/PM/SKEL_PM.SKEL_PM", true},
}};

inline constexpr std::array<WeaponMesh, 5> weapon_meshes_ks23_limbo{{
    {L"/Game/DLC2/Development/LimboWeapon/SkeletalMeshes/SK_ShotgunKS23_Limbo_Base.SK_ShotgunKS23_Limbo_Base",
     L"/Game/Development/Weapons/Shotgun/SKEL_ShotgunKS23.SKEL_ShotgunKS23", false},
    {L"/Game/DLC2/Development/LimboWeapon/SkeletalMeshes/SK_ShotgunKS23_Limbo_Barrel01.SK_ShotgunKS23_Limbo_Barrel01",
     L"/Game/Development/Weapons/Shotgun/SKEL_ShotgunKS23.SKEL_ShotgunKS23", true},
    {L"/Game/DLC2/Development/LimboWeapon/SkeletalMeshes/SK_ShotgunKS23_Limbo_Forestock.SK_ShotgunKS23_Limbo_Forestock",
     L"/Game/Development/Weapons/Shotgun/SKEL_ShotgunKS23.SKEL_ShotgunKS23", true},
    {L"/Game/DLC2/Development/LimboWeapon/SkeletalMeshes/SK_ShotgunKS23_Limbo_Handle01.SK_ShotgunKS23_Limbo_Handle01",
     L"/Game/Development/Weapons/Shotgun/SKEL_ShotgunKS23.SKEL_ShotgunKS23", true},
    {L"/Game/DLC2/Development/LimboWeapon/SkeletalMeshes/SK_ShotgunKS23_Limbo_Reciever01.SK_ShotgunKS23_Limbo_Reciever01",
     L"/Game/Development/Weapons/Shotgun/SKEL_ShotgunKS23.SKEL_ShotgunKS23", true},
}};

inline constexpr std::array<WeaponMesh, 1> weapon_meshes_railgun_limbo{{
    {L"/Game/DLC2/Development/LimboWeapon/SkeletalMeshes/SK_Railgun_Limbo.SK_Railgun_Limbo",
     L"/Game/Development/Weapons/Railgun/SKEL_Railgun.SKEL_Railgun", false},
}};

inline constexpr std::array<WeaponMesh, 1> weapon_meshes_fatboy_limbo{{
    {L"/Game/DLC2/Development/LimboWeapon/SkeletalMeshes/SK_Krepysh_Limbo.SK_Krepysh_Limbo",
     L"/Game/Development/Weapons/Krepysh/SKEL_Krepysh.SKEL_Krepysh", false},
}};

inline constexpr std::array<WeaponMesh, 2> weapon_meshes_pashtet_limbo{{
    {L"/Game/DLC2/Development/LimboWeapon/SkeletalMeshes/SK_Pashtet_Limbo_Base.SK_Pashtet_Limbo_Base",
     L"/Game/Development/Weapons/Pashtet/SKEL_Pashtet.SKEL_Pashtet", false},
    {L"/Game/DLC2/Development/LimboWeapon/SkeletalMeshes/SK_Pashtet_Limbo_Blade01.SK_Pashtet_Limbo_Blade01",
     L"/Game/Development/Weapons/Pashtet/SKEL_Pashtet.SKEL_Pashtet", true},
}};

inline constexpr std::array<WeaponMesh, 1> weapon_meshes_shved_limbo{{
    {L"/Game/DLC2/Development/LimboWeapon/SkeletalMeshes/SK_Shved_Limbo_Base.SK_Shved_Limbo_Base",
     L"/Game/Development/Weapons/Shved/SK_Shved_Base_Skeleton.SK_Shved_Base_Skeleton", false},
}};

inline constexpr std::array<WeaponMesh, 2> weapon_meshes_zvezdochka_limbo{{
    {L"/Game/DLC2/Development/LimboWeapon/SkeletalMeshes/SK_Zvezdochka_Limbo_Base.SK_Zvezdochka_Limbo_Base",
     L"/Game/Development/Weapons/Zvezdochka/SKEL_Zvezdochka.SKEL_Zvezdochka", false},
    {L"/Game/DLC2/Development/LimboWeapon/SkeletalMeshes/SK_Zvezdochka_Limbo_Handle.SK_Zvezdochka_Limbo_Handle",
     L"/Game/Development/Weapons/Zvezdochka/SKEL_Zvezdochka.SKEL_Zvezdochka", false},
}};

inline constexpr std::array<WeaponMesh, 3> weapon_meshes_klusha_dlc4{{
    {L"/Game/DLC4/Core/Weapons/Melee/Klusha/Meshes/SK_KlushaDLC4_Handle.SK_KlushaDLC4_Handle",
     L"/Game/Development/Weapons/Klusha/SKEL_Klusha.SKEL_Klusha", false},
    {L"/Game/DLC4/Core/Weapons/Melee/Klusha/Meshes/SK_KlushaDLC4_Blades_2.SK_KlushaDLC4_Blades_2",
     L"/Game/Development/Weapons/Klusha/SKEL_Klusha.SKEL_Klusha", false},
    {L"/Game/DLC4/Core/Weapons/Melee/Klusha/Meshes/SK_KlushaDLC4_Upgrade_2.SK_KlushaDLC4_Upgrade_2",
     L"/Game/Development/Weapons/Klusha/SKEL_Klusha.SKEL_Klusha", false},
}};

inline constexpr std::array<WeaponMesh, 5> weapon_meshes_secateur_dlc4{{
    {L"/Game/DLC4/Core/Weapons/Range/Plasmagun/Meshes/SK_Plasmagun_Base_DLC4.SK_Plasmagun_Base_DLC4",
     L"/Game/DLC/Core/Weapons/Range/Plasmagun/Development/SKEL_Plasmagun.SKEL_Plasmagun", false},
    {L"/Game/DLC/Core/Weapons/Range/Plasmagun/Development/SK_Plasmagun_Handle.SK_Plasmagun_Handle",
     L"/Game/DLC/Core/Weapons/Range/Plasmagun/Development/SKEL_Plasmagun.SKEL_Plasmagun", false},
    {L"/Game/DLC/Core/Weapons/Range/Plasmagun/Development/SK_Plasmagun_Magazine01.SK_Plasmagun_Magazine01",
     L"/Game/DLC/Core/Weapons/Range/Plasmagun/Development/SKEL_Plasmagun.SKEL_Plasmagun", false},
    {L"/Game/DLC4/Core/Weapons/Range/Plasmagun/Meshes/SK_Plasmagun_Barrel02_DLC4.SK_Plasmagun_Barrel02_DLC4",
     L"/Game/DLC/Core/Weapons/Range/Plasmagun/Development/SKEL_Plasmagun.SKEL_Plasmagun", false},
    {L"/Game/DLC4/Core/Weapons/Range/Plasmagun/Meshes/SK_Plasmagun_Cutter02_DLC4.SK_Plasmagun_Cutter02_DLC4",
     L"/Game/DLC/Core/Weapons/Range/Plasmagun/Development/SKEL_Plasmagun.SKEL_Plasmagun", true},
}};

inline constexpr std::array<WeaponAssets, 26> cosmetic_weapons{{
    {1, "AK47", weapon_meshes_ak47},
    {2, "PM", weapon_meshes_pm},
    {3, "KS23", weapon_meshes_ks23},
    {4, "Electro", weapon_meshes_electro},
    {5, "Dominator", weapon_meshes_dominator},
    {6, "Railgun", weapon_meshes_railgun},
    {7, "FatBoy", weapon_meshes_fatboy},
    {8, "Pashtet", weapon_meshes_pashtet},
    {9, "Shved", weapon_meshes_shved},
    {10, "Snowball", weapon_meshes_snowball},
    {11, "Zvezdochka", weapon_meshes_zvezdochka},
    {12, "Fox", weapon_meshes_fox},
    {14, "Klusha", weapon_meshes_klusha},
    {15, "Secateur", weapon_meshes_secateur},
    {16, "Kuzmich", weapon_meshes_kuzmich},
    {17, "Gromoverzhec", weapon_meshes_gromoverzhec},
    {18, "Ak47Limbo", weapon_meshes_ak47_limbo},
    {19, "PmLimbo", weapon_meshes_pm_limbo},
    {20, "Ks23Limbo", weapon_meshes_ks23_limbo},
    {21, "RailgunLimbo", weapon_meshes_railgun_limbo},
    {22, "FatboyLimbo", weapon_meshes_fatboy_limbo},
    {23, "PashtetLimbo", weapon_meshes_pashtet_limbo},
    {24, "ShvedLimbo", weapon_meshes_shved_limbo},
    {25, "ZvezdochkaLimbo", weapon_meshes_zvezdochka_limbo},
    {26, "KlushaDlc4", weapon_meshes_klusha_dlc4},
    {27, "SecateurDlc4", weapon_meshes_secateur_dlc4},
}};

inline constexpr const WeaponAssets* weapon_assets(std::uint8_t id)
{
    for (const auto& weapon : cosmetic_weapons)
        if (weapon.id == id)
            return &weapon;
    return nullptr;
}

static_assert(weapon_meshes_ak47.size() + weapon_meshes_pm.size() + weapon_meshes_ks23.size() +
                  weapon_meshes_electro.size() + weapon_meshes_dominator.size() +
                  weapon_meshes_railgun.size() + weapon_meshes_fatboy.size() +
                  weapon_meshes_pashtet.size() + weapon_meshes_shved.size() +
                  weapon_meshes_snowball.size() + weapon_meshes_zvezdochka.size() +
                  weapon_meshes_fox.size() + weapon_meshes_klusha.size() +
                  weapon_meshes_secateur.size() +
                  weapon_meshes_kuzmich.size() +
                  weapon_meshes_gromoverzhec.size() +
                  weapon_meshes_ak47_limbo.size() +
                  weapon_meshes_pm_limbo.size() +
                  weapon_meshes_ks23_limbo.size() +
                  weapon_meshes_railgun_limbo.size() +
                  weapon_meshes_fatboy_limbo.size() +
                  weapon_meshes_pashtet_limbo.size() +
                  weapon_meshes_shved_limbo.size() +
                  weapon_meshes_zvezdochka_limbo.size() +
                  weapon_meshes_klusha_dlc4.size() +
                  weapon_meshes_secateur_dlc4.size() ==
              75);
} // namespace ghost
