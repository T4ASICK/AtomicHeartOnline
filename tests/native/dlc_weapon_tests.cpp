#include "ghost/core/protocol.hpp"
#include "ghost/animation/combat_animation.hpp"
#include "ghost/visual/weapon_assets.hpp"
#include "fixtures/gait_fixture.hpp"
#include <iostream>
#include <stdexcept>

void check(bool value, const char* message)
{
    if (!value)
        throw std::runtime_error(message);
}
int main()
{
    try
    {
        using namespace ghost;
        using namespace ghost::gait;
        for (const auto& [name, id] : std::array<std::pair<std::string_view, unsigned>, 25>{{
                 {"BP_PM_C", 2}, {"BP_PM_DLC1_C", 2}, {"BP_ShotgunKS23_DLC1_C", 3},
                 {"BP_Zvezdochka_DLC1_C", 11}, {"BP_Klusha_C", 14},
                 {"BP_Plasmagun_C", 15}, {"BP_AK47_C", 1},
                 {"BP_Kuzmich_C",16}, {"BP_Gromoverzhec_C",17},
                 {"BP_AK47_Limbo_C",18}, {"BP_PM_Limbo_C",19},
                 {"BP_ShotgunKS23_Limbo_C",20}, {"BP_Railgun_Limbo_C",21},
                 {"BP_Krepysh_Limbo_C",22}, {"BP_Pashtet_Limbo_C",23},
                 {"BP_Shved_Limbo_C",24}, {"BP_Zvezdochka_Limbo_C",25},
                 {"BP_AK47_DLC4_C",1}, {"BP_PM_DLC4_C",2}, {"BP_ShotgunKS23_DLC4_C",3},
                 {"BP_Gromoverzhec_DLC4_C",17}, {"BP_Klusha_DLC4_C",26},
                 {"BP_Plasmagun_DLC4_C",27}, {"BP_NewtonEmptyHands_C",0},
                 {"BP_Krepysh_C",7}}})
        {
            check(weapon_id(name) == id && weapon_id(std::string(name) + "_123") == id,
                  "DLC class and numbered instances must resolve to the fixed cosmetic ID");
            check(weapon_id(std::string(name) + "_Attack") == 13 &&
                      weapon_id(std::string(name) + "_0Extra") == 13,
                  "weapon-like attack classes and suffixes cannot select assets");
        }
        check(weapon_id("BP_Plasmagun_Attack_C_0") == 13 &&
                  weapon_id("BP_PM_Pistol_Bullet_C_0") == 13 &&
                  weapon_id("BP_Kuzmich_RMB_Grenade_C_0") == 13 &&
                  weapon_id("BP_ShotgunKS23_Limbo_Shell_C_0") == 13 &&
                  weapon_id("BP_Plasmagun_Attack_DLC4_C_0") == 13,
              "projectiles and attack objects remain unsupported");
        check(weapon_id("") == 0 && !supported_weapon(0) && !supported_weapon(13),
              "empty hands and unknown weapon retain their existing IDs");
        check(melee_weapon(14) && !firearm(14) && firearm(15) && !melee_weapon(15),
              "Klusha swings while Secateur uses firearm aiming and recoil");
        std::size_t parts{};
        for (unsigned id = 1; id <= max_weapon_id; ++id)
        {
            const auto* assets = weapon_assets(static_cast<std::uint8_t>(id));
            check((assets != nullptr) == supported_weapon(id), "only supported IDs have asset profiles");
            if (assets)
                parts += assets->meshes.size();
        }
        check(parts == 75 && weapon_assets(14)->meshes.size() == 3 &&
                  weapon_assets(15)->meshes.size() == 5 &&
                  weapon_assets(16)->meshes.size() == 4 && weapon_assets(17)->meshes.size() == 3 &&
                  weapon_assets(21)->meshes.size() == 1 && weapon_assets(22)->meshes.size() == 1 &&
                  weapon_assets(26)->meshes.size() == 3 && weapon_assets(27)->meshes.size() == 5,
              "DLC weapon profiles include their complete base assemblies");
        check(weapon_assets(18)->meshes[3].attachment_bone == L"mag_jnt" &&
                  weapon_assets(19)->meshes[2].attachment_bone == L"mag_jnt",
              "Limbo magazines keep their independent attachment frames");
        check(!weapon_assets(26)->meshes[1].follow_base_pose &&
                  !weapon_assets(27)->meshes[1].follow_base_pose,
              "DLC4 pieces with different bind skeletons cannot follow master pose");
        check(weapon_surface(26, L"M_Skeletal_Simple", 0, true) == WeaponSurface::Textured &&
                  weapon_surface(27, L"M_Skeletal_Simple", 0, true) == WeaponSurface::Textured &&
                  weapon_surface(26, L"M_Klusha_PolimerIndicator", 0, true) == WeaponSurface::Opaque &&
                  weapon_surface(7, L"M_Props_Glass", 2, true) == WeaponSurface::Opaque &&
                  weapon_surface(5, L"M_Skeletal_Simple", 0, true) == WeaponSurface::Opaque &&
                  weapon_surface(17, L"M_Metal_Chrome", 0, false) == WeaponSurface::MatteMetal &&
                  weapon_surface(16, L"M_OrdinaryOpaque", 0, false) == WeaponSurface::Original,
              "Weapon surface policy must replace depth effects and mirror chrome");
        check(melee_weapon(17) && melee_weapon(26) && firearm(16) && firearm(20) && firearm(27) &&
                  weapon_visual_scale(17) == 1 && weapon_visual_scale(14) == klusha_visual_scale &&
                  weapon_visual_scale(26) == klusha_dlc4_visual_scale,
              "new DLC weapons keep their own type and cosmetic size");

        Rig rig(gait_fixture());
        for (unsigned id = 14; id <= max_weapon_id; ++id)
        {
            CombatState state;
            state.weapon = id;
            state.calibrated = true;
            state.grip = {4, 1, -2, 0, 0, 0, 1, 25, -15, 2, 0, 0, 0, 1, 0, 0, 0, 1};
            CombatAnimator animator;
            for (int frame = 0; frame < 300; ++frame)
            {
                state.pitch = frame < 100 ? -35.0f : 35.0f;
                state.flags = frame < 100 ? 0 : frame < 200 ? Aiming : melee_weapon(id) ? Melee : Firing;
                if (frame % 30 == 0)
                {
                    ++state.shot;
                    ++state.action;
                }
                const auto result = animator.evaluate(rig, rig.forward * 160, state, frame / 30.0);
                check(result.weapon_visible && result.weapon_id == id,
                      "DLC weapon remains visible during walking, aiming and attacks");
                for (const auto& bone : result.pose)
                    check(valid_vector(bone.p), "DLC combat pose remains finite");
                for (const auto chain : {std::array{UpperArmL, LowerArmL, HandL},
                                         std::array{UpperArmR, LowerArmR, HandR}})
                    for (int index = 0; index < 2; ++index)
                        check(std::abs(length(result.pose[chain[index + 1]].p - result.pose[chain[index]].p) -
                                       length(rig.rest[chain[index + 1]].p - rig.rest[chain[index]].p)) < .03f,
                              "DLC grip fitting preserves arm lengths");
            }
            std::string row = "p\tPlayer\ts\t1\t/Game/DLC/Test\t0\t0\t90\t0\t0\t0\t0\t" +
                              std::to_string(id) + "\t0\t0\t0\t0\t0\t0";
            for (int index = 0; index < 18; ++index)
                row += "\t0";
            row += "\tlarisa\n";
            const auto roster = parse_roster("AHGR6\tb\t1\t1\n" + row);
            check(roster && roster->players.front().combat.weapon == id &&
                      roster->players.front().skin == CharacterModel::Larisa,
                  "native roster keeps DLC weapon and character skin together");
            check(!parse_roster("AHGR4\tb\t1\t1\n" + row), "old wire format is explicitly rejected");
        }
        // Variant-specific wire IDs must not change their family's motion. The
        // measured grip remains untouched, so only the cosmetic model differs.
        for (unsigned id = 16; id <= max_weapon_id; ++id)
        {
            if (id == static_cast<unsigned>(WeaponId::Gromoverzhec))
                continue; // The compact mace uses a different carry than the two-ended staff.
            CombatState variant; variant.weapon=id; variant.calibrated=true;
            variant.pitch=-70; variant.flags=Aiming;
            variant.grip={4,1,-2,0,0,0,1,25,-15,2,0,0,0,1,0,0,0,1};
            auto family=variant; family.weapon=weapon_family(id);
            CombatAnimator a,b;
            for (int frame=0;frame<60;++frame)
            {
                const auto actual=a.evaluate(rig,rig.forward*160,variant,frame/30.0);
                const auto expected=b.evaluate(rig,rig.forward*160,family,frame/30.0);
                check(actual.weapon_id==id,"variant cosmetic ID was lost while selecting posture");
                check(length(actual.weapon.p-expected.weapon.p)<.001f,"variant carrier differs from its family");
                for (std::size_t i=0;i<actual.pose.size();++i)
                    check(length(actual.pose[i].p-expected.pose[i].p)<.001f,"variant pose differs from its family");
            }
        }
        std::cout << "DLC class recognition, complete assets, combat poses and network IDs passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
