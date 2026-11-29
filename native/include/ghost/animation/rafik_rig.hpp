#pragma once
#include <array>
#include <string>
#include <string_view>
#include "ghost/animation/rafik_reference.hpp"
#include "ghost/animation/combat_animation.hpp"

namespace ghost::gait
{
// Component-space adapter shared by the live renderer and native pose tests.
// Original reference offsets, three-finger hands and rigid mounting eyes stay
// intact. Only the private mesh's four piston-tip drivers translate axially.
class RafikRig
{
    using Full = std::array<BonePose, rafik_data::count>;
    std::array<bool, rafik_data::count> controlled{};
    std::array<bool, rafik_data::count> upper{};
    std::array<std::array<bool, rafik_data::count>, 2> hand_children{};
    int pelvis, torso, head, neck_base;
    std::array<int, 4> neck;
    std::array<int, 12> tube;
    std::array<float, 12> tube_weight{};
    std::array<std::array<int, 2>, 6> cylinders;
    std::array<std::array<int, 3>, 2> arms;

    static int named(std::wstring_view name)
    {
        for (std::size_t i=0; i<rafik_data::count; ++i)
            if (name==rafik_data::names[i]) return static_cast<int>(i);
        throw std::runtime_error("Rafik reference bone missing");
    }
    static bool child(int bone, int parent)
    {
        for (int i=bone; i>=0; i=rafik_data::parents[i])
            if (i==parent) return true;
        return false;
    }
    static Vec3 point(const BonePose& current, const BonePose& reference, Vec3 value)
    { return current.p+rotate(current.q*inverse(reference.q),value-reference.p); }
    void inherit()
    {
        for (std::size_t i=0; i<pose.size(); ++i)
            if (!controlled[i] && rafik_data::parents[i]>=0)
            {
                const auto parent=static_cast<std::size_t>(rafik_data::parents[i]);
                const auto delta=pose[parent].q*inverse(rafik_data::reference[parent].q);
                pose[i]={point(pose[parent],rafik_data::reference[parent],rafik_data::reference[i].p),
                         delta*rafik_data::reference[i].q};
            }
    }
    void carrier(Presentation& presentation, const BonePose& original, bool two_handed)
    {
        auto& weapon=presentation.weapon;
        const auto turn=original.q*inverse(weapon.q);
        const auto pivot=two_handed ? weapon.p : original.p;
        const int first_side=two_handed ? 0 : 1;
        for (int side=first_side;side<2;++side)
            for (std::size_t i=0;i<pose.size();++i)
                if (hand_children[side][i])
                    pose[i]={pivot+rotate(turn,pose[i].p-weapon.p),turn*pose[i].q};
        weapon={pivot,original.q};
        std::array<std::array<float,2>,2> lengths;
        for (int side=first_side;side<2;++side)
        {
            const auto& a=arms[side];
            lengths[side]={length(rafik_data::reference[a[1]].p-rafik_data::reference[a[0]].p),
                           length(rafik_data::reference[a[2]].p-rafik_data::reference[a[1]].p)};
        }
        Vec3 shift{};
        for (int iteration=0;iteration<64;++iteration)
        {
            const auto previous=shift;
            for (int side=first_side;side<2;++side)
            {
                const auto& a=arms[side];
                const auto along=pose[a[2]].p+shift-pose[a[0]].p;
                const auto distance=length(along);
                const auto first=lengths[side][0], second=lengths[side][1];
                const auto fitted=std::clamp(distance,std::abs(first-second)+.05f,first+second-.05f);
                if (std::abs(fitted-distance)>1e-8f)
                    shift=shift+(distance>1e-8f ? unit(along) : Vec3{1,0,0})*(fitted-distance);
            }
            if (length(shift-previous)<1e-6f) break;
        }
        weapon.p=weapon.p+shift;
        for (int side=first_side;side<2;++side)
        {
            for (std::size_t i=0;i<pose.size();++i)
                if (hand_children[side][i]) pose[i].p=pose[i].p+shift;
            const auto& a=arms[side];
            const auto shoulder=pose[a[0]].p, wrist=pose[a[2]].p;
            const auto distance=length(wrist-shoulder);
            const auto first=lengths[side][0], second=lengths[side][1];
            if (!(std::abs(first-second)<distance && distance<first+second))
                throw std::runtime_error("Rafik carrier exceeds arm reach");
            const auto axis=unit(wrist-shoulder);
            auto pole=pose[a[1]].p-shoulder;
            auto projected=pole-axis*dot(pole,axis);
            if (length(projected)<1e-5f)
            { pole={0,side==0 ? -1.0f : 1.0f,-1}; projected=pole-axis*dot(pole,axis); }
            const auto along=(first*first-second*second+distance*distance)/(2*distance);
            const auto height=std::sqrt(std::max(0.0f,first*first-along*along));
            const auto elbow=shoulder+axis*along+unit(projected)*height;
            pose[a[1]].p=elbow;
            pose[a[0]].q=from_to(rafik_data::reference[a[1]].p-rafik_data::reference[a[0]].p,
                                  elbow-shoulder)*rafik_data::reference[a[0]].q;
            pose[a[1]].q=from_to(rafik_data::reference[a[2]].p-rafik_data::reference[a[1]].p,
                                  wrist-elbow)*rafik_data::reference[a[1]].q;
        }
    }
public:
    Full pose=rafik_data::reference;
    RafikRig()
        : pelvis(named(L"Ass")),torso(named(L"Torso")),head(named(L"Head")),neck_base(named(L"Neck")),
          neck{named(L"Neck2"),named(L"Neck1"),neck_base,head},
          cylinders{{{named(L"Leg1HydraulicU_L"),named(L"Leg1HydraulicD_L")},
                     {named(L"Leg2HydraulicU_L"),named(L"Leg2HydraulicD_L")},
                     {named(L"ArmHydraulicU_L"),named(L"ArmHydraulicD_L")},
                     {named(L"Leg1HydraulicU_R"),named(L"Leg1HydraulicD_R")},
                     {named(L"Leg2HydraulicU_R"),named(L"Leg2HydraulicD_R")},
                     {named(L"ArmHydraulicU_R"),named(L"ArmHydraulicD_R")}}},
          arms{{{named(L"Arm_L"),named(L"ForeArm_L"),named(L"Hand_L")},
                {named(L"Arm_R"),named(L"ForeArm_R"),named(L"Hand_R")}}}
    {
        for (const auto target:rafik_data::targets)
            if (target>=0) controlled[target]=true;
        for (std::size_t i=0;i<pose.size();++i)
        {
            upper[i]=child(static_cast<int>(i),torso);
            for (int side=0;side<2;++side)
                hand_children[side][i]=child(static_cast<int>(i),arms[side][2]);
        }
        for (const auto i:neck) controlled[i]=true;
        for (int i=0;i<12;++i)
        {
            const auto name=L"tube_"+std::wstring(i<9 ? L"0" : L"")+std::to_wstring(i+1)+L"_jnt";
            tube[i]=named(name); controlled[tube[i]]=true;
            if (i) tube_weight[i]=tube_weight[i-1]+length(pose[tube[i]].p-pose[tube[i-1]].p);
        }
        const float begin=tube_weight[7], span=tube_weight[11]-begin;
        for (auto& t:tube_weight) { t=std::max(0.0f,(t-begin)/span); t=t*t*(3-2*t); }
        for (const auto& pair:cylinders) for (const auto i:pair) controlled[i]=true;
        for (const auto& tip:rafik_data::tips) controlled[tip.bone]=true;
    }
    void apply(const std::array<BonePose,58>& canonical, Presentation& presentation,
               const CombatState& state)
    {
        pose=rafik_data::reference;
        for (std::size_t i=0;i<canonical.size();++i)
            if (const auto target=rafik_data::targets[i]; target>=0)
            {
                const auto delta=canonical[i].q*inverse(rafik_data::driver[i].q);
                pose[target]={point(canonical[i],rafik_data::driver[i],pose[target].p),delta*pose[target].q};
            }
        inherit();
        const auto new_p=point(pose[pelvis],rafik_data::reference[pelvis],rafik_data::reference[torso].p);
        const auto new_q=pose[pelvis].q*inverse(rafik_data::reference[pelvis].q)*rafik_data::reference[torso].q;
        const auto old_p=pose[torso].p;
        const auto correction=new_q*inverse(pose[torso].q);
        const auto original_weapon=presentation.weapon;
        for (std::size_t i=0;i<pose.size();++i)
            if (upper[i]) pose[i]={new_p+rotate(correction,pose[i].p-old_p),correction*pose[i].q};
        presentation.weapon={new_p+rotate(correction,presentation.weapon.p-old_p),correction*presentation.weapon.q};
        const bool two_handed=firearm(presentation.weapon_id);
        if (presentation.weapon_visible && (two_handed || klusha_weapon(presentation.weapon_id)))
            carrier(presentation,original_weapon,two_handed);
        const auto body_delta=pose[torso].q*inverse(rafik_data::reference[torso].q);
        const auto pivot=point(pose[torso],rafik_data::reference[torso],rafik_data::reference[neck_base].p);
        // The curved support is rigid in the torso frame. Pitch belongs to the
        // upper Neck hinge; rotating Neck1 about Neck2 opens the lower socket.
        const auto look=body_delta*axis_angle({0,1,0},-std::clamp(state.pitch*.6f,-15.0f,30.0f)*pi/180);
        for (const auto i:neck)
            if (i==neck_base || i==head)
                pose[i]={pivot+rotate(look,rafik_data::reference[i].p-rafik_data::reference[neck_base].p),
                         look*rafik_data::reference[i].q};
            else
                pose[i]={point(pose[torso],rafik_data::reference[torso],rafik_data::reference[i].p),
                         body_delta*rafik_data::reference[i].q};
        const auto head_delta=pose[head].q*inverse(rafik_data::reference[head].q);
        for (int i=0;i<12;++i)
        {
            const auto value=rafik_data::reference[tube[i]].p;
            const auto a=point(pose[torso],rafik_data::reference[torso],value);
            const auto b=point(pose[head],rafik_data::reference[head],value);
            pose[tube[i]].p=a+(b-a)*tube_weight[i];
        }
        for (int i=0;i<12;++i)
        {
            auto delta=i<=7 ? body_delta : head_delta;
            if (i>7 && i<11)
                delta=from_to(rotate(body_delta,rafik_data::reference[tube[i+1]].p-rafik_data::reference[tube[i-1]].p),
                              pose[tube[i+1]].p-pose[tube[i-1]].p)*body_delta;
            pose[tube[i]].q=delta*rafik_data::reference[tube[i]].q;
        }
        for (const auto& pair:cylinders)
        {
            const auto axis=rafik_data::reference[pair[1]].p-rafik_data::reference[pair[0]].p;
            std::array<Quat,2> deltas;
            for (int n=0;n<2;++n)
            {
                const auto i=pair[n], parent=rafik_data::parents[i];
                deltas[n]=pose[parent].q*inverse(rafik_data::reference[parent].q);
                pose[i].p=point(pose[parent],rafik_data::reference[parent],rafik_data::reference[i].p);
            }
            const auto direction=pose[pair[1]].p-pose[pair[0]].p;
            for (int n=0;n<2;++n)
                pose[pair[n]].q=from_to(rotate(deltas[n],axis),direction)*deltas[n]*rafik_data::reference[pair[n]].q;
        }
        for (const auto& tip:rafik_data::tips)
        {
            const auto axis=pose[tip.barrel].p-pose[tip.rod].p;
            const auto extension=std::max(0.0f,length(axis)-tip.tip-tip.sleeve+tip.overlap);
            pose[tip.bone]={pose[tip.rod].p+unit(axis)*extension,pose[tip.rod].q};
        }
        inherit();
        for (const auto& p:pose)
            if (!valid_vector(p.p) || length(p.p)>1000) throw std::runtime_error("Invalid Rafik pose");
    }
};
} // namespace ghost::gait
