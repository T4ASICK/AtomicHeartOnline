#pragma once
#include <cmath>
#include <stdexcept>
#include <vector>
#include "ghost/engine/unreal_api.hpp"

namespace ghost
{
// Freeze our already calculated component pose without reading a live engine
// component. Validate the whole frame before submitting any bone setters.
template <class Names, class Pose>
void apply_cached_component_pose(ue::Reflection& reflection,ue::Object* target,
                                 const Names& names,const Pose& pose)
{
    if (!target || names.size()!=pose.size() || pose.empty() || pose.size()>1024)
        throw std::runtime_error("invalid cached afterimage pose");
    for (const auto& p:pose)
    {
        const double norm=static_cast<double>(p.q.x)*p.q.x+static_cast<double>(p.q.y)*p.q.y+
                          static_cast<double>(p.q.z)*p.q.z+static_cast<double>(p.q.w)*p.q.w;
        if (!std::isfinite(norm) || norm<.98 || norm>1.02 ||
            !std::isfinite(p.p.x) || !std::isfinite(p.p.y) || !std::isfinite(p.p.z))
            throw std::runtime_error("invalid cached afterimage transform");
    }
    for (std::size_t i=0;i<pose.size();++i)
    {
        const auto& p=pose[i];
        ue::Transform t;
        t.translation[0]=p.p.x; t.translation[1]=p.p.y; t.translation[2]=p.p.z;
        t.rotation[0]=p.q.x; t.rotation[1]=p.q.y; t.rotation[2]=p.q.z; t.rotation[3]=p.q.w;
        ue::Reflection::Call set(reflection,L"/Script/Engine.PoseableMeshComponent:SetBoneTransformByName");
        set.set(L"BoneName",names[i]).set(L"InTransform",t)
            .set(L"BoneSpace",static_cast<unsigned char>(1)).run(target);
    }
}

// Capture component-space bones through the checked skinned-mesh getters.
// CopyPoseFromSkeletalComponent reads the source's local transform array without
// checking its length. Master-pose followers can legitimately have no local pose.
inline void snapshot_component_pose(ue::Reflection& reflection, ue::Object* source,
                                    ue::Object* target)
{
    using Call = ue::Reflection::Call;
    if (!source || !target)
        throw std::runtime_error("afterimage pose component expired");
    Call count(reflection, L"/Script/Engine.SkinnedMeshComponent:GetNumBones");
    count.run(source);
    const int bones = count.get<int>();
    if (bones < 1 || bones > 1024)
        throw std::runtime_error("unsupported afterimage bone count");
    std::vector<ue::Name> names;
    std::vector<ue::Transform> pose;
    names.reserve(static_cast<std::size_t>(bones));
    pose.reserve(static_cast<std::size_t>(bones));
    for (int index = 0; index < bones; ++index)
    {
        Call name(reflection, L"/Script/Engine.SkinnedMeshComponent:GetBoneName");
        name.set(L"BoneIndex", index).run(source);
        const auto bone = name.get<ue::Name>();
        Call read(reflection, L"/Script/Engine.SceneComponent:GetSocketTransform");
        read.set(L"InSocketName", bone)
            .set(L"TransformSpace", static_cast<unsigned char>(2)) // RTS_Component
            .run(source);
        const auto transform = read.get<ue::Transform>();
        double norm = 0;
        for (float value : transform.rotation)
            norm += static_cast<double>(value) * value;
        if (!std::isfinite(norm) || norm < .98 || norm > 1.02)
            throw std::runtime_error("invalid afterimage bone rotation");
        for (int axis = 0; axis < 3; ++axis)
            if (!std::isfinite(transform.translation[axis]) ||
                !std::isfinite(transform.scale[axis]))
                throw std::runtime_error("invalid afterimage bone transform");
        names.push_back(bone);
        pose.push_back(transform);
    }
    // Skeleton order puts parents before children. Finish all reads first so a
    // failed capture leaves the previously frozen pose untouched.
    for (std::size_t index = 0; index < pose.size(); ++index)
    {
        Call set(reflection, L"/Script/Engine.PoseableMeshComponent:SetBoneTransformByName");
        set.set(L"BoneName", names[index])
            .set(L"InTransform", pose[index])
            .set(L"BoneSpace", static_cast<unsigned char>(1)) // ComponentSpace
            .run(target);
    }
}
} // namespace ghost
