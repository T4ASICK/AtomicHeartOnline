#pragma once
#include <optional>
#include <string_view>

namespace ghost
{
enum class CharacterModel
{
    Runner,
    StoryP3,
    ProceduralP3,
    Larisa,
    Rafik
};

inline std::optional<CharacterModel> character_model(std::string_view name)
{
    if (name == "runner")
        return CharacterModel::Runner;
    if (name == "story_p3")
        return CharacterModel::StoryP3;
    if (name == "procedural_p3")
        return CharacterModel::ProceduralP3;
    if (name == "larisa")
        return CharacterModel::Larisa;
    if (name == "rafik")
        return CharacterModel::Rafik;
    return {};
}
inline std::string_view character_model_name(CharacterModel model)
{
    switch (model)
    {
    case CharacterModel::Runner:
        return "runner";
    case CharacterModel::StoryP3:
        return "story_p3";
    case CharacterModel::Larisa:
        return "larisa";
    case CharacterModel::Rafik:
        return "rafik";
    default:
        return "procedural_p3";
    }
}
inline bool procedural_model(CharacterModel model)
{
    return model == CharacterModel::ProceduralP3 || model == CharacterModel::Larisa || model == CharacterModel::Rafik;
}
} // namespace ghost
