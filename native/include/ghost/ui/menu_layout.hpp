#pragma once
#include <algorithm>
#include <cmath>
#include <optional>

namespace ghost
{
inline constexpr float menu_width = 960, menu_height = 720;
inline std::optional<float> menu_render_scale(float width, float height, float dpi)
{
    if (!std::isfinite(width) || !std::isfinite(height) || !std::isfinite(dpi) || dpi < .1f ||
        dpi > 8 || width <= 48 || height <= 48)
        return {};
    const float fit = std::min({std::clamp(height / 1080.0f, .85f, 1.5f), (width - 48) / menu_width,
                                (height - 48) / menu_height});
    return fit / dpi;
}
struct MenuViewport
{
    // Size is in viewport layout units; origin is in physical pixels.
    float width,height,left,top;
    bool operator==(const MenuViewport&) const = default;
};
inline std::optional<MenuViewport> menu_viewport(float width,float height,float dpi)
{
    if (!menu_render_scale(width,height,dpi)) return {};
    const auto scale=menu_render_scale(width,height,1);
    // 4:3 dimensions and the top-left origin land on whole physical pixels.
    // ScaleBox performs layout scaling so Slate rasterizes fonts at that size.
    const float units=std::floor(menu_width*(*scale)/4);
    if (units<1) return {};
    const float pixels_x=units*4, pixels_y=units*3;
    return MenuViewport{pixels_x/dpi,pixels_y/dpi,
                        std::floor((width-pixels_x)*.5f),std::floor((height-pixels_y)*.5f)};
}
} // namespace ghost
