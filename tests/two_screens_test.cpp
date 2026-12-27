/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Matthew Stanley */
#include "retro_presentation/two_screens.hpp"
#include <cmath>
#include <cstdio>
using namespace retro::presentation;
#define REQUIRE(x) do{if(!(x)){std::fprintf(stderr,"line %d: %s\n",__LINE__,#x);return false;}}while(0)
namespace {
bool same(const ScreenRect& a, int x, int y, int w, int h) { return a.x == x && a.y == y && a.width == w && a.height == h; }
bool within(const ScreenRect& r, int x, int y) { return x >= r.x && y >= r.y && x < r.x + r.width && y < r.y + r.height; }

// Unequal screens, and an equal pair.
constexpr std::array<ScreenSize, 2> kWide{{{400, 240}, {320, 240}}};
constexpr std::array<ScreenSize, 2> kEqual{{{256, 192}, {256, 192}}};
// Pairs whose sizes and shapes differ much more: a television and a controller's screen.
constexpr std::array<ScreenSize, 2> kTelevision{{{1280, 720}, {854, 480}}}, kLargeTelevision{{{1920, 1080}, {854, 480}}};
TwoScreenConfig config(const std::array<ScreenSize, 2>& screens, TwoScreenMode mode) {
    TwoScreenConfig result;
    result.screens = screens;
    result.mode = mode;
    return result;
}

bool placements() {
    auto c = config(kWide, TwoScreenMode::Stacked);
    auto p = place_two_screens(c);
    REQUIRE(two_screen_windows(c) == 1 && p.count == 2 && p.width == 400 && p.height == 480);
    REQUIRE(p.screens[0].screen == 0 && same(p.screens[0].rect, 0, 0, 400, 240) && p.screens[0].opacity == 100);
    REQUIRE(p.screens[1].screen == 1 && same(p.screens[1].rect, 40, 240, 320, 240) && p.screens[1].opacity == 100);
    REQUIRE(place_two_screens(c, 1).count == 0 && place_two_screens(c, -1).count == 0);
    c.gap = 32;
    p = place_two_screens(c);
    REQUIRE(p.height == 512 && same(p.screens[1].rect, 40, 272, 320, 240));

    c.mode = TwoScreenMode::Separate;  // The gap is for stacked screens only.
    REQUIRE(two_screen_windows(c) == 2);
    p = place_two_screens(c, 0);
    REQUIRE(p.count == 1 && p.width == 400 && p.height == 240 && p.screens[0].screen == 0 && same(p.screens[0].rect, 0, 0, 400, 240));
    p = place_two_screens(c, 1);
    REQUIRE(p.count == 1 && p.width == 320 && p.height == 240 && p.screens[0].screen == 1 && same(p.screens[0].rect, 0, 0, 320, 240));
    REQUIRE(place_two_screens(c, 2).count == 0);

    c = config(kWide, TwoScreenMode::SideBySide);
    p = place_two_screens(c);
    REQUIRE(two_screen_windows(c) == 1 && p.count == 2 && p.width == 720 && p.height == 240 && place_two_screens(c, 1).count == 0);
    REQUIRE(p.screens[0].screen == 0 && same(p.screens[0].rect, 0, 0, 400, 240) && p.screens[0].opacity == 100);
    REQUIRE(p.screens[1].screen == 1 && same(p.screens[1].rect, 400, 0, 320, 240) && p.screens[1].opacity == 100);
    c.gap = 32;
    p = place_two_screens(c);
    REQUIRE(p.width == 752 && p.height == 240 && same(p.screens[1].rect, 432, 0, 320, 240));
    // The lower screen of a pair is centred beside the higher one, whichever that is.
    p = place_two_screens(config(kTelevision, TwoScreenMode::SideBySide));
    REQUIRE(p.width == 2134 && p.height == 720 && same(p.screens[0].rect, 0, 0, 1280, 720) && same(p.screens[1].rect, 1280, 120, 854, 480));
    p = place_two_screens(config(kLargeTelevision, TwoScreenMode::SideBySide));
    REQUIRE(p.width == 2774 && p.height == 1080 && same(p.screens[1].rect, 1920, 300, 854, 480));
    p = place_two_screens(config({{{320, 200}, {200, 320}}}, TwoScreenMode::SideBySide));
    REQUIRE(p.width == 520 && p.height == 320 && same(p.screens[0].rect, 0, 60, 320, 200) && same(p.screens[1].rect, 320, 0, 200, 320));
    p = place_two_screens(config(kTelevision, TwoScreenMode::Stacked));
    REQUIRE(p.width == 1280 && p.height == 1200 && same(p.screens[1].rect, 213, 720, 854, 480));

    c = config(kWide, TwoScreenMode::PictureInPicture);
    const auto inset = [&](InsetCorner corner) { c.corner = corner; return place_two_screens(c).screens[1].rect; };
    p = place_two_screens(c);
    REQUIRE(p.count == 2 && p.width == 400 && p.height == 240 && p.screens[0].screen == 0 && p.screens[1].screen == 1);
    REQUIRE(p.screens[0].opacity == 100 && p.screens[1].opacity == 90);
    REQUIRE(same(inset(InsetCorner::BottomRight), 273, 143, 120, 90) && same(inset(InsetCorner::BottomLeft), 7, 143, 120, 90));
    REQUIRE(same(inset(InsetCorner::TopRight), 273, 7, 120, 90) && same(inset(InsetCorner::TopLeft), 7, 7, 120, 90));
    c.main_screen = 1;
    p = place_two_screens(c);
    REQUIRE(p.width == 320 && p.height == 240 && p.screens[0].screen == 1 && p.screens[1].screen == 0);
    REQUIRE(same(inset(InsetCorner::BottomRight), 163, 143, 150, 90));
    c.inset_height = 1000;  // An inset stays inside the main screen, in its own shape.
    c.inset_margin = 0;
    REQUIRE(same(inset(InsetCorner::TopLeft), 0, 0, 320, 192));
    c.inset_opacity = 250;
    REQUIRE(place_two_screens(c).screens[1].opacity == 100);

    // The equal pair, as its existing host places it.
    c = config(kEqual, TwoScreenMode::PictureInPicture);
    REQUIRE(same(inset(InsetCorner::BottomRight), 154, 114, 96, 72) && same(inset(InsetCorner::TopLeft), 6, 6, 96, 72));
    c = config(kEqual, TwoScreenMode::Stacked);
    c.gap = 88;
    p = place_two_screens(c);
    REQUIRE(p.width == 256 && p.height == 472 && same(p.screens[1].rect, 0, 280, 256, 192));
    REQUIRE(place_two_screens(config({{{0, 240}, {320, 240}}}, TwoScreenMode::Stacked)).count == 0);
    return true;
}

bool drawing() {
    auto c = config(kWide, TwoScreenMode::Stacked);
    auto p = place_two_screens(c);
    auto fit = fit_two_screens(c, p, 1000, 960);
    REQUIRE(same(screen_rect_to_drawable(fit, p, p.screens[0].rect), 100, 0, 800, 480));
    REQUIRE(same(screen_rect_to_drawable(fit, p, p.screens[1].rect), 180, 480, 640, 480));
    // Side by side, with bars above and below.
    const auto beside = config(kTelevision, TwoScreenMode::SideBySide);
    const auto pair = place_two_screens(beside);
    const auto wide = fit_two_screens(beside, pair, 1067, 500);
    REQUIRE(same(screen_rect_to_drawable(wide, pair, pair.screens[0].rect), 0, 70, 640, 360));
    REQUIRE(same(screen_rect_to_drawable(wide, pair, pair.screens[1].rect), 640, 130, 427, 240));
    c.fit = ScreenFit::Integer;
    fit = fit_two_screens(c, p, 1000, 1100);
    REQUIRE(fit.integer_scale == 2 && same(screen_rect_to_drawable(fit, p, p.screens[1].rect), 180, 550, 640, 480));
    REQUIRE(screen_rect_to_drawable({}, p, p.screens[0].rect).width == 0);
    return true;
}

// Every pixel of a drawable: a pointer at its centre reads the screen that is
// drawn there, at the place that is drawn there.
bool pointer(TwoScreenConfig c, int width, int height) {
    for (int window = 0; window < two_screen_windows(c); ++window) {
        const auto p = place_two_screens(c, window);
        const auto fit = fit_two_screens(c, p, width, height);
        std::array<ScreenRect, 2> drawn{};
        for (int i = 0; i < p.count; ++i) drawn[std::size_t(i)] = screen_rect_to_drawable(fit, p, p.screens[std::size_t(i)].rect);
        bool found = false;
        for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
            int shown = -1;
            for (int i = 0; i < p.count; ++i) if (within(drawn[std::size_t(i)], x, y)) shown = i;
            const bool touch = shown >= 0 && p.screens[std::size_t(shown)].screen == c.touch_screen;
            float tx = -1.0f, ty = -1.0f;
            REQUIRE(drawable_point_to_touch(c, window, width, height, float(x) + 0.5f, float(y) + 0.5f, &tx, &ty) == touch);
            if (!touch) { REQUIRE(tx == -1.0f && ty == -1.0f); continue; }
            found = true;
            const auto& size = c.screens[std::size_t(c.touch_screen)];
            REQUIRE(tx >= 0.0f && ty >= 0.0f && tx < float(size.width) && ty < float(size.height));
            float near_x = -1.0f, near_y = -1.0f;
            REQUIRE(drawable_point_to_nearest_touch(c, window, width, height, float(x) + 0.5f, float(y) + 0.5f, &near_x, &near_y));
            REQUIRE(near_x == tx && near_y == ty);
            float back_x = 0.0f, back_y = 0.0f;
            REQUIRE(touch_to_drawable_point(c, window, width, height, tx, ty, &back_x, &back_y));
            REQUIRE(std::fabs(back_x - float(x) - 0.5f) < 0.01f && std::fabs(back_y - float(y) - 0.5f) < 0.01f);
        }
        const bool shows = c.mode != TwoScreenMode::Separate || window == c.touch_screen;
        REQUIRE(found == shows);
        float ignored = 0.0f;
        REQUIRE(touch_to_drawable_point(c, window, width, height, 1.0f, 1.0f, &ignored, &ignored) == shows);
        REQUIRE(drawable_point_to_nearest_touch(c, window, width, height, -9.0f, 1.0f, &ignored, &ignored) == shows);
        REQUIRE(!drawable_point_to_nearest_touch(c, window, 0, 0, 0.0f, 0.0f, &ignored, &ignored));
        REQUIRE(!drawable_point_to_touch(c, window, 0, 0, 0.0f, 0.0f, &ignored, &ignored));
        REQUIRE(!drawable_point_to_touch(c, window, width, height, -1.0f, 1.0f, &ignored, &ignored));
    }
    return true;
}

bool pointers() {
    // A whole scale, scales that are not whole, a smaller drawable, and bars on either side.
    constexpr ScreenSize kDrawables[]{{800, 960}, {613, 377}, {377, 613}, {211, 173}, {1023, 331}};
    for (const auto& screens : {kWide, kEqual, kTelevision, kLargeTelevision})
        for (const auto& drawable : kDrawables)
            for (const auto fit : {ScreenFit::Contain, ScreenFit::Integer}) {
                auto c = config(screens, TwoScreenMode::Stacked);
                c.fit = fit;
                REQUIRE(pointer(c, drawable.width, drawable.height));
                c.gap = 32;
                REQUIRE(pointer(c, drawable.width, drawable.height));
                c.mode = TwoScreenMode::SideBySide;
                REQUIRE(pointer(c, drawable.width, drawable.height));
                c.gap = 0;
                REQUIRE(pointer(c, drawable.width, drawable.height));
                c.mode = TwoScreenMode::Separate;
                REQUIRE(pointer(c, drawable.width, drawable.height));
                c.mode = TwoScreenMode::PictureInPicture;
                for (const auto corner : {InsetCorner::TopLeft, InsetCorner::TopRight, InsetCorner::BottomLeft, InsetCorner::BottomRight})
                    for (c.main_screen = 0; c.main_screen < 2; ++c.main_screen) {
                        c.corner = corner;
                        REQUIRE(pointer(c, drawable.width, drawable.height));
                    }
            }

    // Known points. Stacked, 2x: the lower screen starts at (80, 480).
    float x = 0.0f, y = 0.0f;
    auto c = config(kWide, TwoScreenMode::Stacked);
    REQUIRE(drawable_point_to_touch(c, 0, 800, 960, 80.0f, 480.0f, &x, &y) && x == 0.0f && y == 0.0f);
    REQUIRE(drawable_point_to_touch(c, 0, 800, 960, 719.0f, 959.0f, &x, &y) && x == 319.5f && y == 239.5f);
    REQUIRE(!drawable_point_to_touch(c, 0, 800, 960, 79.0f, 480.0f, &x, &y) && !drawable_point_to_touch(c, 0, 800, 960, 720.0f, 480.0f, &x, &y));
    REQUIRE(!drawable_point_to_touch(c, 0, 800, 960, 400.0f, 479.0f, &x, &y));
    c.gap = 32;  // The gap takes no touch.
    REQUIRE(!drawable_point_to_touch(c, 0, 800, 1024, 400.0f, 500.0f, &x, &y) && drawable_point_to_touch(c, 0, 800, 1024, 400.0f, 544.0f, &x, &y) && x == 160.0f && y == 0.0f);
    // Side by side: the right screen starts at (1280, 120). A finger that leaves it stays at its edge.
    c = config(kTelevision, TwoScreenMode::SideBySide);
    REQUIRE(drawable_point_to_touch(c, 0, 2134, 720, 1280.0f, 120.0f, &x, &y) && x == 0.0f && y == 0.0f);
    REQUIRE(!drawable_point_to_touch(c, 0, 2134, 720, 1279.0f, 360.0f, &x, &y) && !drawable_point_to_touch(c, 0, 2134, 720, 1700.0f, 119.0f, &x, &y));
    REQUIRE(drawable_point_to_nearest_touch(c, 0, 2134, 720, 100.0f, 360.0f, &x, &y) && x == 0.0f && y == 240.0f);
    REQUIRE(drawable_point_to_nearest_touch(c, 0, 2134, 720, 3000.0f, -50.0f, &x, &y) && x > 853.9f && x < 854.0f && y == 0.0f);
    // The touch screen is the inset: only the inset takes touch, over its whole area.
    c = config(kWide, TwoScreenMode::PictureInPicture);
    REQUIRE(!drawable_point_to_touch(c, 0, 400, 240, 100.0f, 100.0f, &x, &y));
    REQUIRE(drawable_point_to_touch(c, 0, 400, 240, 333.0f, 188.0f, &x, &y) && x == 160.0f && y == 120.0f);
    // The touch screen is the main one: the inset blocks touch beneath it.
    c.main_screen = 1;
    REQUIRE(drawable_point_to_touch(c, 0, 320, 240, 100.0f, 100.0f, &x, &y) && x == 100.0f && y == 100.0f);
    REQUIRE(!drawable_point_to_touch(c, 0, 320, 240, 200.0f, 200.0f, &x, &y));
    REQUIRE(drawable_point_to_touch(c, 0, 320, 240, 162.0f, 200.0f, &x, &y) && drawable_point_to_touch(c, 0, 320, 240, 315.0f, 200.0f, &x, &y));
    return true;
}
}  // namespace

int main() {
    if (!placements() || !drawing() || !pointers()) return 1;
    std::puts("two-screen placement, drawable rectangles and pointer mapping passed");
}
