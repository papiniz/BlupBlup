#include "crosshair.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

TEST_CASE("rendered crosshair uses imported ADS and error settings")
{
    const nlohmann::json profile{
        {"advancedOptions", true}, {"adsUsePrimary", false},
        {"ads", {
            {"colorIndex", 8}, {"customColor", "#0a80ff"}, {"outlines", false},
            {"innerOffset", 4.f}, {"innerMovementError", true}, {"innerMovementErrorScale", 2},
            {"innerFiringError", true}, {"innerFiringErrorScale", .5f},
            {"innerVerticalSeparate", true}, {"innerVerticalLength", 10}, {"outerLines", false},
        }},
    };
    av::CrosshairInput input;
    input.ads = true;
    input.movement_error_px = 3;
    input.firing_error_px = 4;
    input.fade = .5f;
    const auto result = av::crosshair_rects(profile, input);
    REQUIRE(result.size() == 4);
    CHECK(result[1].bounds[0] == 12);
    CHECK(result[2].bounds[1] == -22);
    CHECK(result[2].color[3] == doctest::Approx(.4f));
    CHECK(result[2].color[1] == doctest::Approx(128.f / 255));
    CHECK(av::sniper_scope(L"warden"));
    CHECK_FALSE(av::sniper_scope(L"bandit"));
}

TEST_CASE("rendered crosshair supports T-Style top-bar hide and hitFlash color feedback")
{
    const nlohmann::json profile{
        {"colorIndex", 8}, {"color", "#00ffff"}, {"outlines", false},
        {"innerLines", true}, {"innerLength", 5.f}, {"innerThickness", 2.f},
        {"innerOffset", 2.f}, {"outerLines", false},
        {"tStyle", true}, {"hitFlash", true}, {"centerDot", true}, {"centerDotThickness", 2.f},
    };
    av::CrosshairInput input;
    input.hit = false;
    const auto idle_rects = av::crosshair_rects(profile, input);
    // Left, right, bottom (top alpha=0 omitted) + center dot = 4 rects
    REQUIRE(idle_rects.size() == 4);
    CHECK(idle_rects[0].color[1] == doctest::Approx(1.0f));
    CHECK(idle_rects[0].color[2] == doctest::Approx(1.0f));

    input.hit = true;
    input.hit_kill = true;
    const auto kill_rects = av::crosshair_rects(profile, input);
    REQUIRE(kill_rects.size() == 4);
    // Kill flash switches tint to gold (r ~ 1.0, b ~ 0.22).
    CHECK(kill_rects[0].color[0] == doctest::Approx(1.0f));
    CHECK(kill_rects[0].color[2] < 0.35f);
}
