/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Matthew Stanley */
#pragma once

#include "retro_presentation/layout.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace retro::presentation {

// Where the two screens of one console go: stacked or side by side in one window,
// one inset in the other, or each in a window of its own. The screens may differ in size.
// Everything here is presentation: no function owns a window or knows a guest.
//
// Logical units are pixels of the screens. A placement is one window's canvas
// in those units, and the canvas is fitted to the drawable as one picture.
enum class TwoScreenMode : std::uint8_t { Stacked, Separate, PictureInPicture, SideBySide };
enum class InsetCorner : std::uint8_t { TopLeft, TopRight, BottomLeft, BottomRight };
enum class ScreenFit : std::uint8_t { Contain, Integer };

struct ScreenSize {
    int width = 0, height = 0;
};
struct ScreenRect {
    int x = 0, y = 0, width = 0, height = 0;
};

struct TwoScreenConfig {
    std::array<ScreenSize, 2> screens{};  // The upper one is 0, the lower one 1. Side by side the first is on the left.
    TwoScreenMode mode = TwoScreenMode::Stacked;
    ScreenFit fit = ScreenFit::Contain;
    int gap = 0;                   // Stacked: empty lines between the screens, side by side: columns. They take no touch.
    int main_screen = 0;           // Picture in picture: the one that fills the canvas.
    InsetCorner corner = InsetCorner::BottomRight;
    int inset_height = 0;          // 0 is 3/8 of the main screen's height.
    int inset_margin = -1;         // Negative is 1/32 of the main screen's height.
    int inset_opacity = 90;        // Percent. The main screen is always opaque.
    int touch_screen = 1;
};

struct PlacedScreen {
    int screen = 0;
    ScreenRect rect{};
    int opacity = 100;  // Percent.
};
// Draw the screens in this order. A later one covers an earlier one.
struct TwoScreenPlacement {
    int width = 0, height = 0;
    int count = 0;
    std::array<PlacedScreen, 2> screens{};
};

inline int two_screen_windows(const TwoScreenConfig& config) {
    return config.mode == TwoScreenMode::Separate ? 2 : 1;
}

// `window` counts only for separate windows: 0 shows the upper screen, 1 the lower one.
inline TwoScreenPlacement place_two_screens(const TwoScreenConfig& config, int window = 0) {
    TwoScreenPlacement result;
    if (window < 0 || window >= two_screen_windows(config)) return result;
    for (const auto& size : config.screens)
        if (size.width <= 0 || size.height <= 0) return result;
    const auto& upper = config.screens[0];
    const auto& lower = config.screens[1];
    switch (config.mode) {
    case TwoScreenMode::Separate: {
        const auto& size = config.screens[static_cast<std::size_t>(window)];
        result.width = size.width;
        result.height = size.height;
        result.count = 1;
        result.screens[0] = {window, {0, 0, size.width, size.height}, 100};
        break;
    }
    case TwoScreenMode::PictureInPicture: {
        const int main = config.main_screen == 1 ? 1 : 0, inset = main ^ 1;
        const auto& large = config.screens[static_cast<std::size_t>(main)];
        const auto& small = config.screens[static_cast<std::size_t>(inset)];
        const int margin = config.inset_margin < 0 ? large.height / 32 : config.inset_margin;
        const int room_x = std::max(1, large.width - margin * 2), room_y = std::max(1, large.height - margin * 2);
        const int wanted = std::min(config.inset_height > 0 ? config.inset_height : std::max(1, large.height * 3 / 8), room_y);
        const int width = std::clamp(static_cast<int>(std::int64_t(small.width) * wanted / small.height), 1, room_x);
        const int height = std::clamp(static_cast<int>(std::int64_t(width) * small.height / small.width), 1, room_y);
        const bool right = config.corner == InsetCorner::TopRight || config.corner == InsetCorner::BottomRight;
        const bool bottom = config.corner == InsetCorner::BottomLeft || config.corner == InsetCorner::BottomRight;
        result.width = large.width;
        result.height = large.height;
        result.count = 2;
        result.screens[0] = {main, {0, 0, large.width, large.height}, 100};
        result.screens[1] = {inset, {right ? large.width - margin - width : margin,
                                     bottom ? large.height - margin - height : margin, width, height},
                             std::clamp(config.inset_opacity, 0, 100)};
        break;
    }
    case TwoScreenMode::Stacked: {
        const int gap = std::max(0, config.gap);
        result.width = std::max(upper.width, lower.width);
        result.height = upper.height + gap + lower.height;
        result.count = 2;
        result.screens[0] = {0, {(result.width - upper.width) / 2, 0, upper.width, upper.height}, 100};
        result.screens[1] = {1, {(result.width - lower.width) / 2, upper.height + gap, lower.width, lower.height}, 100};
        break;
    }
    case TwoScreenMode::SideBySide: {
        const int gap = std::max(0, config.gap);
        result.width = upper.width + gap + lower.width;
        result.height = std::max(upper.height, lower.height);
        result.count = 2;
        result.screens[0] = {0, {0, (result.height - upper.height) / 2, upper.width, upper.height}, 100};
        result.screens[1] = {1, {upper.width + gap, (result.height - lower.height) / 2, lower.width, lower.height}, 100};
        break;
    }
    }
    return result;
}

inline PresentationLayout fit_two_screens(const TwoScreenConfig& config, const TwoScreenPlacement& placement,
                                          int drawable_width, int drawable_height) {
    return config.fit == ScreenFit::Integer
        ? compute_integer_presentation_layout(drawable_width, drawable_height, placement.width, placement.height)
        : compute_adaptive_presentation_layout(drawable_width, drawable_height, placement.width, placement.height);
}

// The drawable pixels of a logical rectangle: those whose centre it contains.
// A pointer at a pixel's centre is therefore over the screen drawn there, and
// screens that touch in logical units touch in the drawable, without a seam.
inline ScreenRect screen_rect_to_drawable(const PresentationLayout& layout, const TwoScreenPlacement& placement,
                                          const ScreenRect& rect) {
    if (layout.width <= 0 || layout.height <= 0 || placement.width <= 0 || placement.height <= 0) return {};
    const auto edge = [](int logical, int size, int logical_size) {
        return static_cast<int>((std::int64_t(2) * logical * size + logical_size - 1) / (std::int64_t(2) * logical_size));
    };
    const int left = edge(rect.x, layout.width, placement.width);
    const int top = edge(rect.y, layout.height, placement.height);
    return {layout.x + left, layout.y + top, edge(rect.x + rect.width, layout.width, placement.width) - left,
            edge(rect.y + rect.height, layout.height, placement.height) - top};
}

// A point of a window to a pixel of the touch screen. The drawable size and the
// point must have the same units, which may be window units rather than pixels.
// False off the touch screen, and where another screen covers it.
inline bool drawable_point_to_touch(const TwoScreenConfig& config, int window, int drawable_width, int drawable_height,
                                    float x, float y, float* touch_x, float* touch_y) {
    const auto placement = place_two_screens(config, window);
    const auto layout = fit_two_screens(config, placement, drawable_width, drawable_height);
    float logical_x = 0.0f, logical_y = 0.0f;
    if (!presentation_point_to_logical(layout, placement.width, placement.height, x, y, &logical_x, &logical_y)) return false;
    for (int i = placement.count; i-- > 0;) {
        const auto& placed = placement.screens[static_cast<std::size_t>(i)];
        const float in_x = logical_x - static_cast<float>(placed.rect.x), in_y = logical_y - static_cast<float>(placed.rect.y);
        if (in_x < 0.0f || in_y < 0.0f || in_x >= static_cast<float>(placed.rect.width) ||
            in_y >= static_cast<float>(placed.rect.height)) continue;
        if (placed.screen != config.touch_screen) return false;
        const auto& size = config.screens[static_cast<std::size_t>(placed.screen)];
        const float px = in_x * static_cast<float>(size.width) / static_cast<float>(placed.rect.width);
        const float py = in_y * static_cast<float>(size.height) / static_cast<float>(placed.rect.height);
        if (px >= static_cast<float>(size.width) || py >= static_cast<float>(size.height)) return false;
        if (touch_x) *touch_x = px;
        if (touch_y) *touch_y = py;
        return true;
    }
    return false;
}

// The place on the touch screen that is nearest to a point of the window, for a
// finger that has slid off it. Over the screen it is where drawable_point_to_touch
// has it. What covers the screen does not count. False when this window does not
// show the touch screen or has no room for it.
inline bool drawable_point_to_nearest_touch(const TwoScreenConfig& config, int window, int drawable_width,
                                            int drawable_height, float x, float y, float* touch_x, float* touch_y) {
    const auto placement = place_two_screens(config, window);
    const auto layout = fit_two_screens(config, placement, drawable_width, drawable_height);
    if (layout.width <= 0 || layout.height <= 0) return false;
    float logical_x = 0.0f, logical_y = 0.0f;
    (void)presentation_point_to_logical(layout, placement.width, placement.height, x, y, &logical_x, &logical_y);
    const auto nearest = [](float logical, int start, int length, int pixels) {
        const float at = (logical - static_cast<float>(start)) * static_cast<float>(pixels) / static_cast<float>(length);
        return std::clamp(at, 0.0f, std::nextafter(static_cast<float>(pixels), 0.0f));
    };
    for (int i = 0; i < placement.count; ++i) {
        const auto& placed = placement.screens[static_cast<std::size_t>(i)];
        if (placed.screen != config.touch_screen) continue;
        const auto& size = config.screens[static_cast<std::size_t>(placed.screen)];
        if (touch_x) *touch_x = nearest(logical_x, placed.rect.x, placed.rect.width, size.width);
        if (touch_y) *touch_y = nearest(logical_y, placed.rect.y, placed.rect.height, size.height);
        return true;
    }
    return false;
}

// Inverse of drawable_point_to_touch. False when this window does not show the
// touch screen. The point may still be under an inset.
inline bool touch_to_drawable_point(const TwoScreenConfig& config, int window, int drawable_width, int drawable_height,
                                    float touch_x, float touch_y, float* x, float* y) {
    const auto placement = place_two_screens(config, window);
    const auto layout = fit_two_screens(config, placement, drawable_width, drawable_height);
    if (layout.width <= 0 || layout.height <= 0) return false;
    for (int i = 0; i < placement.count; ++i) {
        const auto& placed = placement.screens[static_cast<std::size_t>(i)];
        if (placed.screen != config.touch_screen) continue;
        const auto& size = config.screens[static_cast<std::size_t>(placed.screen)];
        logical_point_to_presentation(layout, placement.width, placement.height,
            static_cast<float>(placed.rect.x) + touch_x * static_cast<float>(placed.rect.width) / static_cast<float>(size.width),
            static_cast<float>(placed.rect.y) + touch_y * static_cast<float>(placed.rect.height) / static_cast<float>(size.height), x, y);
        return true;
    }
    return false;
}

}  // namespace retro::presentation
