#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <exception>
#include <stdexcept>
#include "ghost/visual/visual_state.hpp"
#include "ghost/visual/visual_resources.hpp"
#include "ghost/visual/weapon_assets.hpp"
#include "ghost/engine/transform_validation.hpp"

namespace ghost
{
class WeaponRenderer
{
    using Call = ue::Reflection::Call;
    ue::Api& api;
    ue::Reflection& reflection;
    VisualResources& resources;

    void apply_world_materials(ue::Object* component, unsigned id)
    {
        Call slots(reflection, L"/Script/Engine.PrimitiveComponent:GetNumMaterials");
        slots.run(component);
        const int count = slots.get<int>();
        if (count < 0 || count > 32)
            throw std::runtime_error("unsupported weapon material slots");
        for (int i = 0; i < count; ++i)
        {
            Call material(reflection, L"/Script/Engine.PrimitiveComponent:GetMaterial");
            material.set(L"ElementIndex", i).run(component);
            auto* source = material.get<ue::Object*>();
            if (!source)
                continue;
            Call master(reflection, L"/Script/Engine.MaterialInterface:GetBaseMaterial");
            master.run(source);
            auto* base = master.get<ue::Object*>();
            const auto surface = base ? weapon_surface(id, api.get_name(base),
                api.read_property<unsigned char>(base, L"BlendMode"), source != base) : WeaponSurface::Opaque;
            if (surface == WeaponSurface::Original)
                continue;
            auto* opaque = resources.asset(L"/Game/Mods/AHGhostCoopNavigation/"
                                           L"M_GhostWeaponOpaque.M_GhostWeaponOpaque");
            if (surface == WeaponSurface::Opaque)
            {
                Call set(reflection, L"/Script/Engine.PrimitiveComponent:SetMaterial");
                set.set(L"ElementIndex", i).set(L"Material", opaque).run(component);
                continue;
            }
            Call create(reflection, L"/Script/Engine.PrimitiveComponent:CreateDynamicMaterialInstance");
            create.set(L"ElementIndex", i).set(L"SourceMaterial", opaque).run(component);
            auto* instance = create.get<ue::Object*>();
            if (!instance)
                throw std::runtime_error("weapon world material creation failed");
            if (surface == WeaponSurface::MatteMetal)
            {
                ue::Name tint;
                api.name_ctor(&tint, L"FallbackColor", 1, nullptr);
                Call color(reflection, L"/Script/Engine.MaterialInstanceDynamic:SetVectorParameterValue");
                color.set(L"ParameterName", tint)
                    .set(L"Value", std::array<float, 4>{.28f, .30f, .32f, 1.0f})
                    .run(instance);
                continue;
            }
            Call copy(reflection, L"/Script/Engine.MaterialInstanceDynamic:CopyParameterOverrides");
            copy.set(L"MaterialInstance", source).run(instance);
            ue::Name use_textures;
            api.name_ctor(&use_textures, L"UseOriginalTextures", 1, nullptr);
            Call use(reflection, L"/Script/Engine.MaterialInstanceDynamic:SetScalarParameterValue");
            use.set(L"ParameterName", use_textures).set(L"Value", 1.0f).run(instance);
        }
    }

public:
    WeaponRenderer(ue::Api& a, ue::Reflection& r, VisualResources& cache)
        : api(a), reflection(r), resources(cache)
    {
    }
    void clear(Visual& visual)
    {
        for (const auto& part : visual.weapon_parts)
            if (auto* object = api.weak_get(&part.component))
            {
                Call destroy(reflection, L"/Script/Engine.ActorComponent:K2_DestroyComponent");
                destroy.set(L"Object", object).run(object);
            }
        visual.weapon_parts.clear();
    }
    void update(Visual& visual, const CombatState& state, double now)
    {
        const auto& pose = visual.procedural.presentation;
        const unsigned wanted = visual.procedural.requested_pose_valid && pose &&
                                        pose->weapon_visible && pose->weapon_id == state.weapon &&
                                        supported_weapon(state.weapon)
                                    ? state.weapon
                                    : 0;
        const bool changed = wanted != visual.weapon_kind;
        const bool missing = wanted && (visual.weapon_parts.empty() ||
            std::any_of(visual.weapon_parts.begin(), visual.weapon_parts.end(),
                        [&](const auto& part) { return !api.weak_get(&part.component); }));
        if (changed || (missing && visual.weapon_retry.ready(now)))
        {
            if (changed) visual.weapon_retry.reset();
            clear(visual);
            visual.weapon_kind = wanted;
            visual.weapon_error.clear();
            if (const auto* profile = weapon_assets(static_cast<std::uint8_t>(wanted)))
            {
                try
                {
                    ue::Object* base = nullptr;
                    for (const auto& piece : profile->meshes)
                    {
                        auto* mesh = resources.asset(piece.mesh);
                        if (api.object_property(mesh, L"Skeleton") !=
                            resources.asset(piece.skeleton))
                            throw std::runtime_error("weapon cosmetic skeleton mismatch");
                        Call add(reflection, L"/Script/Engine.Actor:AddComponentByClass");
                        add.set(L"Class", api.require(L"/Script/Engine.SkeletalMeshComponent"))
                            .set(L"bManualAttachment", false)
                            .set(L"RelativeTransform", ue::Transform{})
                            .set(L"bDeferredFinish", false)
                            .run(api.weak_get(&visual.actor));
                        auto* component = add.get<ue::Object*>();
                        if (!component)
                            throw std::runtime_error("weapon cosmetic creation failed");
                        visual.weapon_parts.push_back({api.weak(component), {}});
                        resources.mobility(component);
                        Call collision(reflection,
                                       L"/Script/Engine.PrimitiveComponent:SetCollisionEnabled");
                        collision.set(L"NewType", static_cast<unsigned char>(0)).run(component);
                        resources.boolean(
                            component,
                            L"/Script/Engine.PrimitiveComponent:SetGenerateOverlapEvents",
                            L"bInGenerateOverlapEvents", false);
                        Call set_mesh(reflection,
                                      L"/Script/Engine.SkinnedMeshComponent:SetSkeletalMesh");
                        set_mesh.set(L"NewMesh", mesh).set(L"bReinitPose", true).run(component);
                        apply_world_materials(component, wanted);
                        if (!piece.attachment_bone.empty())
                        {
                            if (!base || piece.follow_base_pose)
                                throw std::runtime_error("invalid independent weapon attachment");
                            ue::Name bone;
                            api.name_ctor(&bone, piece.attachment_bone.data(), 1, nullptr);
                            Call index(reflection,
                                       L"/Script/Engine.SkinnedMeshComponent:GetBoneIndex");
                            index.set(L"BoneName", bone).run(base);
                            if (index.get<int>() < 0)
                                throw std::runtime_error("weapon attachment bone missing");
                            Call socket(reflection,
                                        L"/Script/Engine.SceneComponent:GetSocketTransform");
                            socket.set(L"InSocketName", bone)
                                .set(L"TransformSpace", static_cast<unsigned char>(2))
                                .run(base);
                            const auto t = socket.get<ue::Transform>();
                            auto& attachment = visual.weapon_parts.back().attachment;
                            attachment.p = {t.translation[0], t.translation[1], t.translation[2]};
                            attachment.q = {t.rotation[0], t.rotation[1], t.rotation[2],
                                            t.rotation[3]};
                            const auto& q = attachment.q;
                            const float norm = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
                            if (!gait::valid_vector(attachment.p) || length(attachment.p) > 200 ||
                                !std::isfinite(norm) || std::abs(norm - 1) > .02f)
                                throw std::runtime_error("invalid weapon attachment frame");
                            if (!unit_xyz_scale(t.scale))
                                throw std::runtime_error("unsupported weapon attachment scale");
                            attachment.q = gait::normalized(attachment.q);
                        }
                        if (base && piece.follow_base_pose)
                        {
                            Call master(
                                reflection,
                                L"/Script/Engine.SkinnedMeshComponent:SetMasterPoseComponent");
                            master.set(L"NewMasterBoneComponent", base)
                                .set(L"bForceUpdate", true)
                                .run(component);
                        }
                        if (!base)
                            base = component;
                    }
                    visual.weapon_retry.reset();
                }
                catch (const std::exception& error)
                {
                    clear(visual);
                    visual.weapon_error = error.what();
                    visual.weapon_retry.failed(now);
                }
            }
        }
        if (!wanted)
            return;
        const auto& frame = pose->weapon;
        const float scale = weapon_visual_scale(wanted);
        for (const auto& part : visual.weapon_parts)
            if (auto* component = api.weak_get(&part.component))
            {
                Call move_part(reflection,
                               L"/Script/Engine.SceneComponent:K2_SetRelativeTransform");
                move_part.set(L"NewTransform", weapon_part_transform(frame, part.attachment, scale))
                    .set(L"bSweep", false)
                    .set(L"bTeleport", true)
                    .run(component);
            }
    }
};
} // namespace ghost
