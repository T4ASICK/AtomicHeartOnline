#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#include "ghost/animation/rafik_rig.hpp"
#include "ghost/animation/character_grip.hpp"
#include "ghost/core/character_model.hpp"

using namespace ghost;
using namespace ghost::gait;
void check(bool value,const char* message)
{ if (!value) throw std::runtime_error(message); }
BonePose read(std::istream& input)
{
    BonePose p;
    if (!(input>>p.p.x>>p.p.y>>p.p.z>>p.q.x>>p.q.y>>p.q.z>>p.q.w))
        throw std::runtime_error("Truncated Rafik fixture");
    return p;
}
int bone(std::wstring_view name)
{
    for (std::size_t i=0;i<rafik_data::count;++i)
        if (name==rafik_data::names[i]) return static_cast<int>(i);
    throw std::runtime_error("Missing neck test bone");
}
void neck_mounts()
{
    const auto torso=bone(L"Torso"), hinge=bone(L"Neck"), head=bone(L"Head");
    for (const float tilt:{-.6f,0.0f,.6f})
        for (const float pitch:{-90.0f,0.0f,90.0f})
        {
            auto canonical=rafik_data::driver;
            canonical[0].q=axis_angle({0,0,1},.4f)*axis_angle({0,1,0},tilt)*canonical[0].q;
            canonical[0].p=canonical[0].p+Vec3{7,-3,4};
            RafikRig robot; Presentation frame{}; CombatState state{}; state.pitch=pitch;
            robot.apply(canonical,frame,state);
            const auto body=robot.pose[torso].q*inverse(rafik_data::reference[torso].q);
            for (const auto i:{bone(L"Neck2"),bone(L"Neck1"),hinge})
            {
                const auto local=rotate(inverse(body),robot.pose[i].p-robot.pose[torso].p);
                check(length(local-(rafik_data::reference[i].p-rafik_data::reference[torso].p))<.001f,
                      "Rafik curved neck detached from torso");
                if (i!=hinge)
                    check(length(rotate(robot.pose[i].q*inverse(rafik_data::reference[i].q),{1,0,0})-
                                 rotate(body,{1,0,0}))<.001f,"Rafik curved neck rotates out of its socket");
            }
            const auto look=body*axis_angle({0,1,0},-std::clamp(pitch*.6f,-15.0f,30.0f)*pi/180);
            const auto expected=robot.pose[hinge].p+
                rotate(look,rafik_data::reference[head].p-rafik_data::reference[hinge].p);
            check(length(robot.pose[head].p-expected)<.001f,"Rafik head pitches about wrong hinge");
            check(length(rotate(robot.pose[head].q*inverse(rafik_data::reference[head].q),{1,0,0})-
                         rotate(look,{1,0,0}))<.001f,"Rafik head pitch ignores torso frame");
        }
}
void dlc_grips()
{
    Pose rest;
    std::copy_n(rafik_data::driver.begin(), Count, rest.begin());
    const Rig rig(rest, .8f, .3f);
    const auto hand_rig = [&](int side)
    {
        std::array<BonePose, 15> fingers;
        std::copy_n(rafik_data::driver.begin() + Count + 6 + side * 15, 15, fingers.begin());
        return HandRig(rest[side == 0 ? HandL : HandR], fingers, side == 0);
    };
    const std::array hands{hand_rig(0), hand_rig(1)};
    const std::array palms{hands[0].grip_center(), hands[1].grip_center()};
    const auto wrist_left = bone(L"Hand_L"), wrist_right = bone(L"Hand_R"), torso = bone(L"Torso");
    for (const unsigned id : {14u, 15u, 16u, 17u, 26u, 27u})
    {
        const auto grip = cosmetic_weapon_grip(id);
        check(grip.has_value(), "Missing DLC mesh grip");
        CombatState network{};
        network.weapon = id;
        auto state = fit_cosmetic_grip(network, *grip, palms);
        network.calibrated = true;
        network.grip.fill(80.f);
        check(fit_cosmetic_grip(network, *grip, palms).grip == state.grip,
              "First-person sample moved a fixed DLC mesh grip");
        CombatAnimator animator;
        RafikRig robot;
        // Mesh-space endpoints of the two shafts, rounded outward.
        const float shaft_half = id == static_cast<unsigned>(WeaponId::KlushaDLC4) ? 165.f : 145.f;
        for (int frame = 0; frame < 320; ++frame)
        {
            const int phase = frame / 40;
            state.pitch = phase % 2 ? 65.f : -65.f;
            state.flags = phase == 1 ? Aiming : phase == 2 ? Sprinting : phase == 3 ? Crouched :
                          phase == 4 ? Airborne : phase == 5 ? Casting :
                          phase == 6 ? (firearm(id) ? Reloading : Melee) :
                          phase == 7 ? (firearm(id) ? Firing : Melee) : 0u;
            state.ability = phase == 5 ? 3u : 0u;
            state.action = static_cast<unsigned>(phase);
            state.shot = static_cast<unsigned>(frame / 7);
            const auto velocity = phase < 2 ? Vec3{} : rig.forward * (phase == 2 ? 650.f : 240.f);
            auto frame_pose = animator.evaluate(rig, velocity, state, frame / 30.0, {}, &hands[0]);
            auto canonical = rafik_data::driver;
            std::copy(frame_pose.pose.begin(), frame_pose.pose.end(), canonical.begin());
            for (int side = 0; side < 2; ++side)
                canonical[side == 0 ? HandL : HandR].q =
                    hands[side].orient_axes(frame_pose.finger_axis[side], frame_pose.thumb_axis[side]);
            robot.apply(canonical, frame_pose, state);
            check(frame_pose.weapon_visible, "DLC weapon disappeared with a valid assembly");
            const auto palm = [&](int side)
            {
                const auto& wrist = robot.pose[side == 0 ? wrist_left : wrist_right];
                const auto basis = wrist.q * inverse(hands[side].orient_axes({1, 0, 0}, {0, 1, 0}));
                return wrist.p + rotate(basis, palms[side]);
            };
            const auto contact = [&](Vec3 point)
            {
                return frame_pose.weapon.p + rotate(frame_pose.weapon.q, point * weapon_visual_scale(id));
            };
            check(length(palm(1) - contact(grip->primary)) < .02f,
                  "DLC mesh detached from Rafik's carrier hand");
            if (firearm(id) && phase < 2)
                check(length(palm(0) - contact(grip->support)) < 1.f,
                      "DLC mesh detached from Rafik's supporting hand");
            if (klusha_weapon(id))
            {
                const auto lower = contact({0, 0, -shaft_half}), upper = contact({0, 0, shaft_half});
                check(lower.z > 0, "Klusha blade dropped below the foot plane");
                if (phase < 2)
                {
                    const auto shaft = unit(upper - lower);
                    check(dot(shaft, rig.right) > .55f && dot(shaft, Vec3{0, 0, 1}) > .72f,
                          "Klusha ready pose lost its diagonal carry");
                    check(frame_pose.pose[HandR].p.z < frame_pose.pose[UpperArmR].p.z - 12.f,
                          "Klusha ready pose raised the carrier wrist to the shoulder");
                }
                for (int sample = 0; sample <= 20; ++sample)
                {
                    const auto point = lower + (upper - lower) * (sample / 20.f);
                    const auto offset = point - robot.pose[torso].p;
                    if (offset.z < -10.f || offset.z > 42.f)
                        continue;
                    const auto forward = dot(offset, rig.forward) / 22.f;
                    const auto lateral = dot(offset, rig.right) / 25.f;
                    check(forward * forward + lateral * lateral > 1,
                          "Klusha shaft cut across Rafik's body");
                }
            }
        }
    }
}

int main(int argc,char** argv)
{
    try
    {
        check(character_model("rafik")==CharacterModel::Rafik,"Rafik skin whitelist");
        check(procedural_model(CharacterModel::Rafik),"Rafik must use mechanical animator");
        neck_mounts();
        dlc_grips();
        RafikRig robot;
        Presentation frame{}; CombatState state{};
        robot.apply(rafik_data::driver,frame,state);
        for (const auto& p:robot.pose)
            check(valid_vector(p.p),"Nonfinite Rafik reference pose");
        if (argc==2)
        {
            std::ifstream input(argv[1]);
            int count=0,controls=0;
            check(static_cast<bool>(input>>count>>controls) && count>0 && controls==68,"Invalid differential fixture");
            std::vector<int> indices(static_cast<std::size_t>(controls));
            for (auto& i:indices) check(static_cast<bool>(input>>i) && i>=0 && i<84,"Invalid target index");
            float maximum=0;
            for (int f=0;f<count;++f)
            {
                int visible=0;
                check(static_cast<bool>(input>>frame.weapon_id>>visible>>state.pitch),"Invalid frame header");
                frame.weapon_visible=visible!=0;
                frame.weapon=read(input);
                std::array<BonePose,58> canonical;
                for (auto& p:canonical) p=read(input);
                robot.apply(canonical,frame,state);
                for (const auto i:indices)
                {
                    const auto expected=read(input);
                    const auto error=length(robot.pose[i].p-expected.p);
                    maximum=std::max(maximum,error);
                    if (error>.04f)
                        throw std::runtime_error("Rafik preview/live position differs at frame "+std::to_string(f)+" bone "+std::to_string(i)+" error "+std::to_string(error));
                    const auto& q=robot.pose[i].q; const auto& e=expected.q;
                    check(std::abs(std::abs(q.x*e.x+q.y*e.y+q.z*e.z+q.w*e.w)-1)<.00005f,"Rafik preview/live rotation differs");
                }
                const auto expected=read(input);
                check(length(frame.weapon.p-expected.p)<.04f,"Rafik carrier position differs");
                const auto& q=frame.weapon.q; const auto& e=expected.q;
                check(std::abs(std::abs(q.x*e.x+q.y*e.y+q.z*e.z+q.w*e.w)-1)<.00005f,"Rafik carrier rotation differs");
            }
            std::cout<<"Rafik preview/live differential: "<<count<<" frames, maximum position error "<<maximum<<" cm\n";
        }
        std::cout<<"Rafik skin and mechanical rig tests passed\n";
        return 0;
    }
    catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
