/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Matthew Stanley */
// The plan of the shown pictures, with a clock that is made up. The shaders need a device: their hosts test them.
#include "retro_presentation/interpolation.hpp"
#include "retro_presentation/interpolation_glsl.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>
using namespace retro::presentation;
#define REQUIRE(x) do{if(!(x)){std::fprintf(stderr,"line %d: %s\n",__LINE__,#x);return false;}}while(0)
namespace {
constexpr std::uint64_t kStart = 1000000000, kMs = 1000000;
using Frames = std::vector<InterpolatedFrame>;
// A source of so many pictures a second and a host that takes each frame at the time it is due.
struct Run {
    InterpolationSchedule plan;
    std::uint64_t now = kStart, source = 7 * kStart;
    Frames shown;
    explicit Run(std::uint32_t rate) : plan(rate) {}
    std::uint64_t picture(std::uint64_t period, bool blends = true, std::uint64_t said = 0) { return plan.arrive({now, source, said ? said : period, blends}); }
    void go(std::uint64_t by) { // the host's clock and the source's
        const std::uint64_t until = now + by;
        InterpolatedFrame f;
        while (plan.next(now, f)) { shown.push_back(f); now = std::max(now, f.due); if (now >= until) break; }
        now = until;
        source += by;
    }
};

bool twice() {
    // 30 to 60: one picture halfway between any two, all of them on one grid, and nothing left out.
    Run run(60);
    std::vector<std::uint64_t> came;
    for (int i = 0; i < 300; ++i) { came.push_back(run.now); REQUIRE(run.picture(33333333) == std::uint64_t(i + 1)); run.go(33333333); }
    REQUIRE(run.shown.size() == 599 && !run.plan.left_out() && !run.plan.waiting() && run.plan.oldest() == 300);
    for (std::size_t i = 0; i < run.shown.size(); ++i) {
        const auto& f = run.shown[i];
        REQUIRE(f.made() == (i % 2 == 1) && f.to == (i + 1) / 2 + 1 && f.from == (f.made() ? f.to - 1 : f.to) && f.time == (f.made() ? 0.5f : 1.0f));
        if (i) REQUIRE(f.due - run.shown[i - 1].due == run.plan.spacing());
        // What the player waits longer for is a slot and a quarter at most, give or take half of one for the grid.
        if (!f.made()) { const auto later = f.due - came[f.to - 1]; REQUIRE(later >= 12 * kMs && later <= 30 * kMs); }
    }
    REQUIRE(run.shown[0].due - kStart == 20833334);
    return true;
}

bool many() {
    struct Case { std::uint32_t rate; std::uint64_t period; } all[] = {{120, 33333333}, {144, 33333333}, {165, 33333333}, {240, 33333333}, {360, 33333333}, {120, 16666667}, {144, 16666667}, {240, 16666667}};
    for (const auto& one : all) {
        Run run(one.rate);
        for (int i = 0; i < 600; ++i) { run.picture(one.period); run.go(one.period); }
        const double wanted = double(one.period) * 600 / 1e9 * one.rate;
        REQUIRE(std::fabs(double(run.shown.size() + run.plan.left_out()) - wanted) <= wanted / 100 + 2 && run.plan.left_out() <= 2);
        for (std::size_t i = 1; i < run.shown.size(); ++i) {
            const auto &before = run.shown[i - 1], &f = run.shown[i];
            REQUIRE(f.to >= before.to && f.time > 0 && f.time <= 1 && (f.to > before.to || f.time > before.time));
            // The first picture is alone: what lies between it and the second one is known only when that has come.
            REQUIRE(f.due >= before.due && (i == 1 || f.due - before.due <= 2 * run.plan.spacing()));
        }
    }
    // A whole number of slots: always as many, at even steps.
    Run even(120);
    for (int i = 0; i < 50; ++i) { even.picture(33333333); even.go(33333333); }
    int between = 0;
    for (const auto& f : even.shown) if (f.to == 30 && f.made()) REQUIRE(f.time == float(++between) / 4);
    REQUIRE(between == 3);
    return true;
}

bool at_rate() {
    // A source that has all the pictures itself: each at once, and none made. A late one is no reason to change that.
    Run run(60);
    for (int i = 0; i < 40; ++i) { const auto now = run.now; run.picture(16666667); run.go(i == 20 ? 33333333 : 16666667); REQUIRE(run.shown.size() == std::size_t(i + 1) && run.shown.back().due == now && !run.shown.back().made()); }
    // It gets slower, for good: then there is something between. And back.
    for (int i = 0; i < 10; ++i) { run.picture(33333333, true, 16666667); run.go(33333333); }
    REQUIRE(run.shown[run.shown.size() - 2].made());
    for (int i = 0; i < 12; ++i) { run.picture(16666667); run.go(16666667); }
    run.picture(16666667);
    const auto now = run.now; run.go(16666667);
    REQUIRE(!run.shown.back().made() && run.shown.back().due == now);
    return true;
}

bool pauses() {
    // Another place or size: finished pictures alone, still on the grid.
    Run run(60);
    for (int i = 0; i < 10; ++i) { run.picture(33333333, i % 2 == 0); run.go(33333333); }
    int made = 0;
    for (const auto& f : run.shown) if (f.made()) { ++made; REQUIRE(f.to % 2 == 1); }
    REQUIRE(made == 4);
    // Pictures that nothing is made of do not wait for the next one, and the first other one after them is on a grid again.
    Run plain(60);
    for (int i = 0; i < 5; ++i) { const auto now = plain.now; plain.plan.arrive({now, plain.source, 33333333, true, true}); plain.go(33333333); REQUIRE(plain.shown.size() == std::size_t(i + 1) && plain.shown.back().due == now); }
    plain.picture(33333333);
    REQUIRE(plain.plan.waiting());
    plain.go(33333333);
    REQUIRE(!plain.shown.back().made() && plain.shown.back().to == 6 && plain.shown.back().due > plain.now - 33333333);
    // The source stands still: the last picture that waits is shown at once, and nothing is made across the gap.
    for (const std::uint32_t rate : {60u, 120u}) {
        Run still(rate);
        InterpolatedFrame f;
        for (int i = 0; i < 2; ++i) { still.picture(33333333); still.now += 33333333; still.source += 33333333; }
        REQUIRE(still.plan.waiting() && still.plan.oldest() == 1);
        still.now += 200 * kMs; still.source += 200 * kMs;
        REQUIRE(still.picture(33333333) == 3);
        // With a grid ahead the new one is due later. Without it is due as well, and then the old one is no use to anybody.
        if (rate == 60) REQUIRE(still.plan.next(still.now, f) && f.to == 2 && !f.made() && f.due == still.now && still.plan.oldest() == 3);
        REQUIRE(still.plan.next(still.now, f) && f.to == 3 && !f.made() && !still.plan.waiting());
    }
    return true;
}

bool behind() {
    // A host that stood still shows the newest picture and goes on from there.
    for (const std::uint32_t rate : {60u, 240u}) {
        Run run(rate);
        InterpolatedFrame f;
        for (int i = 0; i < 4; ++i) { run.picture(33333333); run.now += 33333333; run.source += 33333333; }
        run.now += 30 * kMs;
        REQUIRE(run.plan.next(run.now, f) && f.to == 4 && !f.made() && !run.plan.next(run.now, f) && run.plan.left_out() && run.plan.oldest() == 4);
    }
    // More finished pictures than slots, from a source that says nothing of itself.
    Run fast(60);
    std::uint64_t to = 0;
    for (int i = 0; i < 100; ++i) { fast.plan.arrive({fast.now, 0, 0, true}); fast.go(4 * kMs); }
    fast.go(100 * kMs);
    for (const auto& f : fast.shown) { REQUIRE(!f.made() && f.to > to); to = f.to; }
    REQUIRE(to == 100);
    // The end: what waits becomes the last picture.
    Run end(120);
    end.picture(33333333); end.go(33333333); end.picture(33333333);
    end.plan.only_newest(end.now);
    InterpolatedFrame f;
    REQUIRE(end.plan.next(end.now, f) && !f.made() && f.to == 2 && f.due == end.now && !end.plan.waiting());
    end.plan.only_newest(end.now);
    REQUIRE(!end.plan.waiting());
    return true;
}

bool shaders() {
    REQUIRE(interpolation_reduction(480) == 1 && interpolation_reduction(720) == 1 && interpolation_reduction(1080) == 2 && interpolation_reduction(1440) == 2 && interpolation_reduction(2160) == 3 && interpolation_reduction(4320) == 6);
    for (const char* text : {kInterpolationReduce, kInterpolationMotion, kInterpolationScene, kInterpolationSynthesize}) REQUIRE(!std::strncmp(text, "#version 450\n", 13) && std::strstr(text, "void main()"));
    return sizeof(InterpolationConstants) == 16;
}
}  // namespace

int main() {
    const bool good = twice() && many() && at_rate() && pauses() && behind() && shaders();
    if (good) std::puts("interpolation schedule: ok");
    return good ? 0 : 1;
}
