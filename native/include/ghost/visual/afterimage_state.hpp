#pragma once
#include <array>
#include <string>
#include <vector>
#include "ghost/core/dash_trail.hpp"
#include "ghost/engine/object_lifetime.hpp"

namespace ghost
{
struct AfterimageState
{
    struct Copy
    {
        ue::Weak actor, body, material;
        std::vector<ue::Weak> weapons;
        unsigned weapon_kind{};
        bool visible{};
    };
    DashTrail clock;
    std::array<Copy, DashTrail::capacity> copies;
    double fade_at{}, retry_at{};
    std::string error;
};
} // namespace ghost
