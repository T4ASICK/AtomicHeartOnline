#pragma once
#include <string>
#include <vector>
#include "ghost/visual/ghost_model.hpp"
#include "ghost/visual/ghost_procedural.hpp"
#include "ghost/visual/ghost_tag.hpp"
#include "ghost/visual/afterimage_state.hpp"
#include "ghost/core/retry_backoff.hpp"

namespace ghost
{
inline ue::Transform weapon_part_transform(const gait::BonePose& frame,
                                           const gait::BonePose& attachment, float scale)
{
    const auto position = frame.p + gait::rotate(frame.q, attachment.p * scale);
    const auto rotation = frame.q * attachment.q;
    ue::Transform result;
    result.translation[0] = position.x;
    result.translation[1] = position.y;
    result.translation[2] = position.z;
    result.rotation[0] = rotation.x;
    result.rotation[1] = rotation.y;
    result.rotation[2] = rotation.z;
    result.rotation[3] = rotation.w;
    result.scale[0] = result.scale[1] = result.scale[2] = scale;
    return result;
}

struct Visual
{
    ue::Weak actor, component;
    std::vector<ue::Weak> followers;
    Tag tag;
    std::string name;
    bool running{};
    bool ready{};
    CharacterModel model{CharacterModel::Runner};
    PoseClock pose_clock;
    float animation_length{};
    ProceduralPose procedural;
    struct WeaponPart
    {
        ue::Weak component;
        gait::BonePose attachment;
    };
    std::vector<WeaponPart> weapon_parts;
    unsigned weapon_kind{};
    std::string weapon_error;
    RetryBackoff weapon_retry;
    AfterimageState afterimages;
};
} // namespace ghost
