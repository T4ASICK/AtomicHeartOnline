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
        for (const auto& [name, id] : std::array<std::pair<std::string_view, unsigned>, 7>{{
                 {"BP_PM_C", 2}, {"BP_PM_DLC1_C", 2}, {"BP_ShotgunKS23_DLC1_C", 3},
                 {"BP_Zvezdochka_DLC1_C", 11}, {"BP_Klusha_C", 14},
                 {"BP_Plasmagun_C", 15}, {"BP_AK47_C", 1}}})
        {
            check(weapon_id(name) == id && weapon_id(std::string(name) + "_123") == id,
                  "DLC class and numbered instances must resolve to the fixed cosmetic ID");
            check(weapon_id(std::string(name) + "_Attack") == 13 &&
                      weapon_id(std::string(name) + "_0Extra") == 13,
                  "weapon-like attack classes and suffixes cannot select assets");
        }
        check(weapon_id("BP_Plasmagun_Attack_C_0") == 13 &&
                  weapon_id("BP_PM_Pistol_Bullet_C_0") == 13,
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
        check(parts == 39 && weapon_assets(14)->meshes.size() == 3 &&
                  weapon_assets(15)->meshes.size() == 5,
              "DLC weapon profiles include their complete base assemblies");

        Rig rig(gait_fixture());
        for (unsigned id : {14u, 15u})
        {
            CombatState state;
            state.weapon = id;
            state.calibrated = true;
            state.grip = {4, 1, -2, 0, 0, 0, 1, 25, -15, 2, 0, 0, 0, 1, 0, 0, 0, 1};
            CombatAnimator animator;
            for (int frame = 0; frame < 300; ++frame)
            {
                state.pitch = frame < 100 ? -35.0f : 35.0f;
                state.flags = frame < 100 ? 0 : frame < 200 ? Aiming : id == 14 ? Melee : Firing;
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
        std::cout << "DLC class recognition, complete assets, combat poses and network IDs passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
