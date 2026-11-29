#pragma once
#include <array>
#include <exception>
#include <stdexcept>
#include "ghost/visual/visual_state.hpp"
#include "ghost/visual/visual_resources.hpp"
#include "ghost/visual/pose_snapshot.hpp"

namespace ghost
{
// Four pooled visual-only actors per peer. Frozen poses are written once on
// capture; the fade only changes one material scalar at 30 Hz. No names/UI.
class AfterimageRenderer
{
    using Call = ue::Reflection::Call;
    ue::Api& api;
    ue::Reflection& reflection;
    VisualResources& resources;
    ue::Name opacity_name{}, tint_name{};
    bool names_ready{};

    void hidden(AfterimageState::Copy& copy, bool hide)
    {
        if (auto* actor = api.weak_get(&copy.actor))
            resources.boolean(actor, L"/Script/Engine.Actor:SetActorHiddenInGame", L"bNewHidden",
                              hide);
        copy.visible = !hide;
    }
    ue::Object* component(ue::Object* actor, ue::Object* mesh, bool poseable)
    {
        Call add(reflection, L"/Script/Engine.Actor:AddComponentByClass");
        add.set(L"Class", api.require(poseable ? L"/Script/Engine.PoseableMeshComponent"
                                               : L"/Script/Engine.SkeletalMeshComponent"))
            .set(L"bManualAttachment", false)
            .set(L"RelativeTransform", ue::Transform{})
            .set(L"bDeferredFinish", false)
            .run(actor);
        auto* result = add.get<ue::Object*>();
        if (!result)
            throw std::runtime_error("afterimage component creation failed");
        resources.mobility(result);
        Call collision(reflection, L"/Script/Engine.PrimitiveComponent:SetCollisionEnabled");
        collision.set(L"NewType", static_cast<unsigned char>(0)).run(result);
        resources.boolean(result, L"/Script/Engine.PrimitiveComponent:SetGenerateOverlapEvents",
                          L"bInGenerateOverlapEvents", false);
        resources.boolean(result, L"/Script/Engine.PrimitiveComponent:SetCastShadow",
                          L"NewCastShadow", false);
        Call set_mesh(reflection, L"/Script/Engine.SkinnedMeshComponent:SetSkeletalMesh");
        set_mesh.set(L"NewMesh", mesh).set(L"bReinitPose", true).run(result);
        return result;
    }
    void material(ue::Object* component, ue::Object* instance)
    {
        if (!instance)
            throw std::runtime_error("afterimage material expired");
        Call count(reflection, L"/Script/Engine.PrimitiveComponent:GetNumMaterials");
        count.run(component);
        const int slots = count.get<int>();
        if (slots < 1 || slots > 32)
            throw std::runtime_error("unsupported afterimage material slots");
        for (int i = 0; i < slots; ++i)
        {
            Call set(reflection, L"/Script/Engine.PrimitiveComponent:SetMaterial");
            set.set(L"ElementIndex", i).set(L"Material", instance).run(component);
        }
    }
    void create(AfterimageState::Copy& copy, const Visual& visual, ue::Object* world)
    {
        if (auto* old = api.weak_get(&copy.actor))
        {
            Call destroy(reflection, L"/Script/Engine.Actor:K2_DestroyActor");
            destroy.run(old);
        }
        copy = {};
        Vec3 position{};
        ue::Rotation rotation{};
        auto* actor = api.spawn(world, api.require(L"/Script/Engine.SkeletalMeshActor"), &position,
                                &rotation);
        if (!actor)
            throw std::runtime_error("afterimage actor spawn failed");
        copy.actor = api.weak(actor);
        hidden(copy, true);
        resources.boolean(actor, L"/Script/Engine.Actor:SetActorEnableCollision",
                          L"bNewActorEnableCollision", false);
        resources.mobility(api.object_property(actor, L"SkeletalMeshComponent"));
        const auto& profile = model_assets(visual.model);
        auto* body = component(actor, resources.asset(profile.body), true);
        copy.body = api.weak(body);
        Call dynamic(reflection,
                     L"/Script/Engine.PrimitiveComponent:CreateDynamicMaterialInstance");
        dynamic.set(L"ElementIndex", 0)
            .set(L"SourceMaterial",
                 resources.asset(
                     L"/Game/Mods/AHGhostCoopNavigation/M_GhostAfterimageMasked.M_GhostAfterimageMasked"))
            .run(body);
        auto* instance = dynamic.get<ue::Object*>();
        copy.material = api.weak(instance);
        material(body, instance);
        for (auto path : profile.followers)
        {
            if (path.empty())
                continue;
            auto* follower = component(actor, resources.asset(path), false);
            material(follower, instance);
            Call pose(reflection, L"/Script/Engine.SkinnedMeshComponent:SetMasterPoseComponent");
            pose.set(L"NewMasterBoneComponent", body).set(L"bForceUpdate", true).run(follower);
        }
    }
    void body_pose(ue::Object* body, const Visual& visual)
    {
        const auto& source = visual.procedural;
        if (visual.model==CharacterModel::Rafik)
        {
            if (!source.rafik || !source.requested_pose_valid)
                throw std::runtime_error("Rafik afterimage source pose unavailable");
            apply_cached_component_pose(reflection,body,source.rafik_bones,source.rafik->pose);
            return;
        }
        if (!procedural_model(visual.model))
        {
            snapshot_component_pose(reflection, api.weak_get(&visual.component), body);
            return;
        }
        if (!source.requested_pose_valid)
            throw std::runtime_error("afterimage source pose unavailable");
        for (std::size_t i = 0; i < source.requested_pose.size(); ++i)
        {
            if (i >= gait::Count && i < gait::Count + 6 && !source.twist_present[i - gait::Count])
                continue;
            const auto bone =
                i < gait::Count ? source.bones[i]
                : i < gait::Count + 6
                    ? source.twist_bones[i - gait::Count]
                    : source.hands[(i - gait::Count - 6) / 15].bones[(i - gait::Count - 6) % 15];
            const auto& pose = source.requested_pose[i];
            ue::Transform transform;
            transform.translation[0] = pose.p.x;
            transform.translation[1] = pose.p.y;
            transform.translation[2] = pose.p.z;
            transform.rotation[0] = pose.q.x;
            transform.rotation[1] = pose.q.y;
            transform.rotation[2] = pose.q.z;
            transform.rotation[3] = pose.q.w;
            Call set(reflection, L"/Script/Engine.PoseableMeshComponent:SetBoneTransformByName");
            set.set(L"BoneName", bone)
                .set(L"InTransform", transform)
                .set(L"BoneSpace", static_cast<unsigned char>(1))
                .run(body);
        }
    }
    void weapon_pose(AfterimageState::Copy& copy, const Visual& visual)
    {
        if (copy.weapon_kind != visual.weapon_kind ||
            copy.weapons.size() != visual.weapon_parts.size())
        {
            for (const auto& handle : copy.weapons)
                if (auto* part = api.weak_get(&handle))
                {
                    Call destroy(reflection, L"/Script/Engine.ActorComponent:K2_DestroyComponent");
                    destroy.set(L"Object", part).run(part);
                }
            copy.weapons.clear();
            for (const auto& source : visual.weapon_parts)
            {
                auto* mesh = api.object_property(api.weak_get(&source.component), L"SkeletalMesh");
                if (!mesh)
                    throw std::runtime_error("afterimage weapon mesh expired");
                auto* part = component(api.weak_get(&copy.actor), mesh, true);
                copy.weapons.push_back(api.weak(part));
                material(part, api.weak_get(&copy.material));
            }
            copy.weapon_kind = visual.weapon_kind;
        }
        for (std::size_t i = 0; i < copy.weapons.size(); ++i)
        {
            const auto& source_part = visual.weapon_parts[i];
            auto* source = api.weak_get(&source_part.component);
            auto* part = api.weak_get(&copy.weapons[i]);
            if (!source || !part)
                throw std::runtime_error("afterimage weapon component expired");
            snapshot_component_pose(reflection, source, part);
            // Body and parts use the same actor-relative pose for this capture.
            Call move(reflection, L"/Script/Engine.SceneComponent:K2_SetRelativeTransform");
            move.set(L"NewTransform",
                     weapon_part_transform(visual.procedural.presentation.value().weapon,
                                           source_part.attachment,
                                           weapon_visual_scale(visual.weapon_kind)))
                .set(L"bSweep", false)
                .set(L"bTeleport", true)
                .run(part);
        }
    }

public:
    AfterimageRenderer(ue::Api& a, ue::Reflection& r, VisualResources& cache)
        : api(a), reflection(r), resources(cache)
    {
    }
    void remove(AfterimageState& trail)
    {
        for (auto& copy : trail.copies)
            if (auto* actor = api.weak_get(&copy.actor))
            {
                Call destroy(reflection, L"/Script/Engine.Actor:K2_DestroyActor");
                destroy.run(actor);
            }
        trail = {};
    }
    void update(Visual& visual, const State& state, Vec3 origin, float yaw, double now)
    {
        auto& trail = visual.afterimages;
        if (now < trail.retry_at)
            return;
        try
        {
            const auto capture = trail.clock.update(state.position, state.combat, now);
            if (capture)
            {
                if (!names_ready)
                {
                    api.name_ctor(&opacity_name, L"Opacity", 1, nullptr);
                    api.name_ctor(&tint_name, L"Tint", 1, nullptr);
                    names_ready = true;
                }
                auto& copy = trail.copies[*capture];
                if (!api.weak_get(&copy.actor) || !api.weak_get(&copy.body) ||
                    !api.weak_get(&copy.material))
                    create(copy, visual, api.get_world(api.weak_get(&visual.actor)));
                Call move(reflection, L"/Script/Engine.Actor:K2_SetActorLocationAndRotation");
                move.set(L"NewLocation", origin)
                    .set(L"NewRotation", ue::Rotation{0, yaw, 0})
                    .set(L"bSweep", false)
                    .set(L"bTeleport", true)
                    .run(api.weak_get(&copy.actor));
                body_pose(api.weak_get(&copy.body), visual);
                weapon_pose(copy, visual);
                const auto tint = DashTrail::color(*capture);
                Call color(reflection,
                           L"/Script/Engine.MaterialInstanceDynamic:SetVectorParameterValue");
                color.set(L"ParameterName", tint_name)
                    .set(L"Value", std::array<float, 4>{tint.x, tint.y, tint.z, 1})
                    .run(api.weak_get(&copy.material));
                trail.fade_at = 0;
                trail.error.clear();
            }
            if (now < trail.fade_at)
                return;
            trail.fade_at = now + 1.0 / 30;
            for (std::size_t i = 0; i < trail.copies.size(); ++i)
            {
                auto& copy = trail.copies[i];
                const float opacity = trail.clock.opacity(i, now);
                if (opacity <= 0)
                {
                    if (copy.visible)
                        hidden(copy, true);
                    continue;
                }
                auto* instance = api.weak_get(&copy.material);
                if (!instance)
                    throw std::runtime_error("afterimage material expired during fade");
                Call fade(reflection,
                          L"/Script/Engine.MaterialInstanceDynamic:SetScalarParameterValue");
                fade.set(L"ParameterName", opacity_name).set(L"Value", opacity).run(instance);
                if (!copy.visible)
                    hidden(copy, false);
            }
        }
        catch (const std::exception& error)
        {
            // An optional effect/old PAK must never disable the connected peer.
            const std::string message = error.what();
            remove(trail);
            trail.error = message;
            trail.retry_at = now + 5;
        }
    }
};
} // namespace ghost
