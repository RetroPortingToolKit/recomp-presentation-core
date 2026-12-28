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
constexpr std::uint64_t kStart = 1000000000, kMs = 1000000, kMargin = InterpolationSchedule::kMargin;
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
        REQUIRE(f.made() == (i % 2 == 1) && f.to == (i + 1) / 2 + 1 && f.from == (f.made() ? f.to - 1 : f.to) && f.time == (f.made() ? 0.5f : 1.0f) && f.planned);
        // Two slots are not quite a thirtieth of a second in whole nanoseconds, and the grid follows.
        if (i) { const auto step = f.due - run.shown[i - 1].due, slot = run.plan.spacing(); REQUIRE(step >= slot && step - slot <= 10); }
        // What the player waits longer for is one slot and the margin, and all of that is there for whoever makes the one between.
        const auto later = f.due - came[f.to - 1], all = kMargin + (f.made() ? 0 : run.plan.spacing());
        REQUIRE(later + 100 >= all && later <= all + 100);
    }
    return true;
}

// A host as it is: a picture is finished when the GPU is through with it, 10 ms after it was handed in and up to 8 ms later than that
// without any order; making one between takes its time too, and nothing else is made meanwhile.
struct Host {
    InterpolationSchedule plan;
    std::uint64_t period, making, now = kStart, late_by = 0;
    std::vector<std::uint64_t> finished, swapped; // swapped: by the source's clock
    std::size_t arrived = 0;
    std::vector<unsigned> between; // how many made ones each picture has had before it
    unsigned shown = 0, made = 0, late = 0;
    Host(std::uint32_t rate, std::uint64_t each, std::uint64_t takes, unsigned pictures) : plan(rate), period(each), making(takes) {
        for (unsigned i = 0; i < pictures; ++i) { finished.push_back(kStart + i * period + 10 * kMs + i * 5 % 9 * kMs); swapped.push_back(kStart + (i + 1) * period); }
        between.resize(pictures);
    }
    // The source itself is uneven, and the GPU is not: these are its steps, over and over.
    Host(std::uint32_t rate, std::uint64_t each, std::uint64_t takes, unsigned pictures, const std::vector<std::uint64_t>& steps) : plan(rate), period(each), making(takes) {
        std::uint64_t at = kStart;
        for (unsigned i = 0; i < pictures; at += steps[i++ % steps.size()]) { finished.push_back(at + 10 * kMs); swapped.push_back(at + 6 * kStart); }
        between.resize(pictures);
    }
    void until(std::uint64_t at) {
        for (; arrived < finished.size() && finished[arrived] <= at; ++arrived) plan.arrive({finished[arrived], swapped[arrived], period, true, false, making});
        now = std::max(now, at);
    }
    void run() {
        for (;;) {
            InterpolatedFrame f;
            if (!plan.next(now, f)) {
                if (arrived == finished.size()) return;
                until(finished[arrived]);
                continue;
            }
            until(now + (f.made() ? making : 0));
            until(f.due);
            ++shown;
            made += f.made();
            if (f.made()) ++between[f.to - 1];
            if (now > f.due + 2 * kMs) { ++late; late_by += now - f.due; }
        }
    }
};
bool uneven() {
    struct Case { std::uint32_t rate; std::uint64_t period, making; } all[] = {{60, 33333333, 4 * kMs}, {120, 33333333, 4 * kMs}, {144, 33333333, 3 * kMs}, {240, 33333333, 2 * kMs}, {120, 16666667, 4 * kMs}, {60, 50000000, 4 * kMs}};
    for (const auto& one : all) {
        constexpr unsigned pictures = 600;
        Host host(one.rate, one.period, one.making, pictures);
        host.run();
        const double wanted = double(one.period) * pictures / 1e9 * one.rate;
        std::printf("%u a second of %.0f, uneven: %u shown, %u made, %u late, %llu left out\n", one.rate, 1e9 / double(one.period), host.shown, host.made, host.late, (unsigned long long)host.plan.left_out());
        REQUIRE((host.late + host.plan.left_out()) * 100 <= host.shown && host.shown >= wanted * 0.98 && host.made >= (wanted - pictures) * 0.98);
    }
    return true;
}

// The source hands its pictures in unevenly, by its own clock. As long as it keeps its period on average, each picture has as many others before it as with even ones.
bool uneven_source() {
    const std::uint64_t each = 33333333;
    const std::vector<std::vector<std::uint64_t>> keeps = {
        {42 * kMs, 24666666}, {24666666, 42 * kMs}, {42 * kMs, 42 * kMs, 24666666, 24666666}, {each + 11 * kMs, each, each - 11 * kMs},
        {each + 7 * kMs, each + 5 * kMs, each - 4 * kMs, each - 8 * kMs}};
    for (const std::uint32_t rate : {60u, 120u, 240u})
        for (const auto& steps : keeps) {
            constexpr unsigned pictures = 600;
            Host host(rate, each, rate == 240 ? 2 * kMs : 4 * kMs, pictures, steps);
            host.run();
            const unsigned usual = rate / 30 - 1;
            unsigned good = 0;
            for (unsigned i = 1; i < pictures; ++i) good += host.between[i] == usual;
            std::printf("%u a second, steps of %.0f and %.0f ms: %u of %u have their %u, %u late, %llu left out, %llu unplanned\n", rate, double(steps[0]) / 1e6, double(steps[1]) / 1e6, good, pictures - 1, usual, host.late,
                (unsigned long long)host.plan.left_out(), (unsigned long long)host.plan.unplanned());
            REQUIRE(good * 100 >= (pictures - 1) * 98 && (host.late + host.plan.left_out() + host.plan.unplanned()) * 100 <= host.shown && !host.plan.gaps());
        }
    return true;
}
// Whatever is missing between two pictures has one name, and only one.
bool counted() {
    const std::uint64_t each = 33333333;
    const auto run = [&](std::vector<std::uint64_t> steps, unsigned pictures) { Host host(60, each, 4 * kMs, pictures, steps); host.run(); return host; };
    const auto even = run({each}, 300);
    REQUIRE(even.made == 299 && !even.late && !even.plan.left_out() && !even.plan.gaps() && !even.plan.unplanned());
    // One picture of the source in fifty is missing: the two places before the next one that nobody could fill are the source's, and the third is filled.
    std::vector<std::uint64_t> dropped(50, each);
    dropped.back() = 2 * each;
    const auto gap = run(dropped, 600);
    REQUIRE(gap.made == 599 && gap.plan.gaps() == 22 && !gap.plan.left_out() && !gap.plan.unplanned() && !gap.late);
    // Too uneven for a plan: two come at once, and then nothing for long. Whatever a picture has more than its one, another has less.
    const auto wild = run({49 * kMs, 17666666}, 300);
    REQUIRE(wild.plan.unplanned() + wild.plan.left_out() + wild.plan.gaps() + wild.made >= 299 && wild.plan.unplanned() >= 100);
    // Pictures of two sizes have nothing between them, and a pause is none of all this.
    Run sizes(60);
    for (int i = 0; i < 20; ++i) { sizes.picture(each, i != 10); sizes.go(each); }
    REQUIRE(sizes.plan.unplanned() == 1 && !sizes.plan.gaps() && !sizes.plan.left_out());
    sizes.go(200 * kMs);
    sizes.picture(each);
    REQUIRE(sizes.plan.unplanned() == 1 && !sizes.plan.gaps());
    // A host that comes late has left something out, and not the source.
    Run host(120);
    for (int i = 0; i < 10; ++i) { host.picture(each); host.go(each); }
    host.picture(each);
    InterpolatedFrame f;
    while (host.plan.next(host.now + 25 * kMs, f)) {}
    REQUIRE(host.plan.left_out() && !host.plan.gaps() && !host.plan.unplanned());
    // It says that it is slow, and is as fast as what is shown.
    Run fast(60);
    for (int i = 0; i < 40; ++i) { fast.picture(16666667, true, each); fast.go(16666667); }
    REQUIRE(fast.plan.unplanned() >= 32);
    // Many between: that a period is no whole number of slots is no loss.
    for (const std::uint32_t rate : {120u, 144u, 165u, 240u, 360u}) { Run many(rate); for (int i = 0; i < 300; ++i) { many.picture(each); many.go(each); } REQUIRE(!many.plan.unplanned() && !many.plan.gaps()); }
    return true;
}

// How long after its later picture was finished the first one between two is due.
std::vector<std::int64_t> room(const Frames& shown, const std::vector<std::uint64_t>& came) {
    std::vector<std::int64_t> out(came.size(), -1);
    for (const auto& f : shown) if (f.made() && out[f.to - 1] < 0) out[f.to - 1] = std::int64_t(f.due) - std::int64_t(came[f.to - 1]);
    return out;
}
bool grid() {
    const auto near = [](std::int64_t is, std::uint64_t wanted, std::int64_t by) { return is >= std::int64_t(wanted) - by && is <= std::int64_t(wanted) + by; };
    // The first picture was 8 ms early, or 8 ms late, for all that follow: the margin is what it is to be after a while, and no step is seen.
    for (const bool early : {true, false}) {
        Run run(60);
        std::vector<std::uint64_t> came;
        if (!early) run.now += 8 * kMs;
        for (int i = 0; i < 400; ++i) { came.push_back(run.now); run.picture(33333333); if (!i) { if (early) run.now += 8 * kMs; else run.now -= 8 * kMs; } run.go(33333333); }
        const auto all = room(run.shown, came);
        REQUIRE(near(all[399], kMargin, 100000) && run.shown.size() == 799 && !run.plan.left_out());
        if (early) REQUIRE(near(all[80], kMargin, 100000)); // what is late is followed sooner than what is early
        for (std::size_t i = 1; i < run.shown.size(); ++i) { const auto step = run.shown[i].due - run.shown[i - 1].due, slot = run.plan.spacing(); REQUIRE(step + kMs >= slot && step <= slot + kMs); }
    }
    // A source that gets slower than it says: the lead grows with it, once.
    Run slow(60);
    std::vector<std::uint64_t> came;
    for (int i = 0; i < 60; ++i) { const std::uint64_t period = i < 20 ? 33333333 : 50000000; came.push_back(slow.now); slow.picture(period, true, 33333333); slow.go(period); }
    const auto all = room(slow.shown, came);
    for (int i = 40; i < 60; ++i) REQUIRE(near(all[i], kMargin, 100000));
    REQUIRE(slow.shown[slow.shown.size() - 3].made() && slow.shown[slow.shown.size() - 2].made() && slow.plan.left_out() <= 8);
    // A host that needs longer for making one has more time for it, up to a limit.
    for (const std::uint64_t needs : {9 * kMs, 40 * kMs}) {
        Run run(60);
        std::vector<std::uint64_t> when;
        for (int i = 0; i < 100; ++i) { when.push_back(run.now); run.plan.arrive({run.now, run.source, 33333333, true, false, i < 10 ? 0 : needs}); run.go(33333333); }
        REQUIRE(near(room(run.shown, when)[5], kMargin, 1000) && near(room(run.shown, when)[99], needs == 9 * kMs ? 13 * kMs : 2 * kMargin, 100000));
    }
    // The display has another rate than was thought, or another display is there.
    Run run(60);
    std::size_t before = 0;
    for (int i = 0; i < 120; ++i) {
        if (i == 40) run.plan.pace(16683350); // 59.94
        if (i == 80) { before = run.shown.size(); run.plan.pace(8333333); }
        run.picture(33333333);
        run.go(33333333);
    }
    for (std::size_t i = 100; i < before; ++i) { const auto step = run.shown[i].due - run.shown[i - 1].due; REQUIRE(step >= 16683350 - kMs && step <= 16683350 + kMs && run.shown[i].made() != run.shown[i - 1].made()); }
    unsigned between = 0;
    for (const auto& f : run.shown) between += f.made() && f.to == 110;
    REQUIRE(between == 3 && before == 159);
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
    for (int i = 0; i < 40; ++i) { const auto now = run.now; run.picture(16666667); run.go(i == 20 ? 33333333 : 16666667); REQUIRE(run.shown.size() == std::size_t(i + 1) && run.shown.back().due == now && !run.shown.back().made() && !run.shown.back().planned); }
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
        REQUIRE(still.plan.next(still.now, f) && f.to == 2 && !f.made() && f.due == still.now && still.plan.oldest() == 3);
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
    const bool good = twice() && uneven() && uneven_source() && counted() && grid() && many() && at_rate() && pauses() && behind() && shaders();
    if (good) std::puts("interpolation schedule: ok");
    return good ? 0 : 1;
}
