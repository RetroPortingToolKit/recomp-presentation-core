/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Matthew Stanley */
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <deque>

namespace retro::presentation {

// When the pictures of a source are shown, and which others are made between them, for a host that shows
// more pictures a second than its source finishes. The rule is that of the GameCube engine
// (gc-wii-core, native/gx/scanout_interpolation.inc); interpolation_glsl.hpp has its three passes.
//
// Everything here is presentation: the source is never held up and never hears of it. There is no thread and no clock: the host says
// what time it is, in nanoseconds of one clock of its own, takes one frame after the other and shows each when it is due.
struct InterpolatedFrame {
    std::uint64_t due = 0;
    std::uint64_t expires = 0;        // after this it is left out; 0: a finished picture, which is late rather than missing
    std::uint64_t from = 0, to = 0;   // the numbers of the two finished pictures around it
    float time = 1;                   // how far from the one to the other; 1: `to` itself
    bool planned = true;              // false: due when it came or at once, so nothing says of it whether the host is late
    bool made() const { return time < 1; }
};

// The lead. The first picture between A and B is due kMargin after B is finished, as B's go: that is for making it, and for a B that comes
// later than the ones before it. So with N slots from A to B, B itself is shown N - 1 slots and kMargin after it was finished. 30 pictures a
// second to 60: 24.7 ms. All frames lie on one grid. It follows the source by at most kMostShift a picture, which nobody sees,
// so that neither the first picture nor clocks that drift apart decide for good how much of the margin is there.
class InterpolationSchedule {
public:
    static constexpr std::uint32_t kMostBetween = 11;      // 30 finished pictures a second to 360 shown ones
    static constexpr std::uint64_t kMargin = 8000000;      // more if the host needs more for making one, up to twice that
    static constexpr std::uint64_t kMostShift = 1000000;
    explicit InterpolationSchedule(std::uint32_t rate) : spacing_(kSecond / std::clamp<std::uint32_t>(rate, 1, 1000)) {}
    // Shown from now on is a frame every so many nanoseconds: what the display really does (59.94 is not 60), or another display.
    void pace(std::uint64_t spacing) {
        spacing = std::max<std::uint64_t>(spacing, 1000000);
        if (spacing == spacing_) return;
        spacing_ = spacing;
        slots_ = 0;
    }

    struct Arrival {
        std::uint64_t now = 0;    // the host's clock when the picture was finished, by the device that draws it: when it was handed in says nothing
        std::uint64_t source = 0; // a clock of the source for the same picture, in nanoseconds, if there is one: it does not have the jitter of the drawing. 0: none
        std::uint64_t period = 0; // what the source says that it needs for one picture. 0: it does not say
        bool blends = true;       // whether it can be mixed with the picture before it: they have one size and one place
        bool at_once = false;     // nothing is ever made of pictures like this one, so it need not wait for the next: shown now
        std::uint64_t needs = 0;  // how long the host has needed of late from here until a made one could be shown. 0: not known
    };
    // A picture is finished. Returns its number; the first one is 1.
    std::uint64_t arrive(const Arrival& a) {
        const std::uint64_t interval = a.now > last_ ? a.now - last_ : 0;
        const bool running = newest_ && interval < kPause;
        const std::uint64_t own = a.source > last_source_ && last_source_ ? a.source - last_source_ : 0;
        const bool steady = own && own < kPause;
        const std::uint64_t taken = steady ? own : interval;
        if (!running) only_newest(a.now);
        last_ = a.now;
        last_source_ = a.source;
        const std::uint64_t number = ++newest_;

        // A source that finishes as many pictures as are to be shown gains nothing by a grid ahead of it, and would only be shown later.
        // Several have to say so, one way or the other: a single late picture changes nothing.
        const std::uint64_t enough = spacing_ * 9 / 8;
        if (number == 1) at_rate_ = a.period && a.period <= enough ? kAtRateMost : 0;
        else if (running) at_rate_ = taken <= enough ? std::min(at_rate_ + 1, kAtRateMost) : std::max(at_rate_ - 4, 0);
        if (a.at_once || at_rate_ >= kAtRate) {
            if (running && !a.at_once && a.period > enough) unplanned_ += lasts(a.period) - 1; // it says of itself that it is slower
            left_out_ += queue_.size();
            queue_.clear();
            slot_ = base_ = 0;
            slots_ = other_ = 0;
            finished(number, a.now, false);
            return number;
        }

        // How far the source has gone on: by whole periods if it keeps to them, as each single step has some jitter, and what one
        // picture is late the next one is early. Not if it is halfway between two, nor if several in a row are off to the same side: then it has another pace.
        std::uint64_t step = a.period ? 0 : steady ? own : 0;
        if (a.period) {
            const std::uint64_t whole = std::max<std::uint64_t>((taken + a.period / 2) / a.period, 1) * a.period;
            const std::uint64_t off = whole > taken ? whole - taken : taken - whole;
            if (!running || off <= a.period / 4) odd_ = 0;
            else odd_ = taken > whole ? std::max(odd_, 0) + 1 : std::min(odd_, 0) - 1;
            step = off <= a.period * 2 / 5 && std::abs(odd_) < kOdd ? whole : steady ? own : 0;
        }
        // When this one was to be finished, by the ones before it. Late ones count for more than early ones: the margin is for those.
        if (!running || !base_ || !step) base_ = a.now;
        else {
            base_ += step;
            const std::uint64_t off = a.now > base_ ? a.now - base_ : base_ - a.now;
            if (off > kFar) base_ = a.now;
            else if (a.now > base_) base_ += off / 4;
            else base_ -= std::min<std::uint64_t>(off / 32, 300000);
        }
        // How many slots a picture lasts: what is begun of one counts whole, so that all that is made for it has its time. It is a matter
        // of the lead, so one long picture does not change it.
        const std::uint64_t all = !running ? a.period : step ? step : taken, length = std::min(all, kLongestPeriod);
        const std::uint32_t usual = slots_;
        const std::uint32_t wanted = std::uint32_t(std::clamp<std::uint64_t>((length + spacing_ * 7 / 8 - 1) / spacing_, 1, kMostBetween + 1));
        if (!running || !slots_ || wanted == slots_) { slots_ = wanted; other_ = 0; }
        else if (++other_ >= kOthers) { slots_ = wanted; other_ = 0; }

        const std::uint64_t margin = std::clamp(a.needs + kMargin / 2, kMargin, 2 * kMargin);
        const std::uint64_t target = base_ + (slots_ - 1) * spacing_ + margin;
        std::uint64_t real = target;
        std::uint64_t phases = 0;
        if (running && slot_) {
            const std::uint64_t slots = target > slot_ ? (target - slot_ + spacing_ / 2) / spacing_ : 0;
            if (!slots && !queue_.empty() && !queue_.back().made() && queue_.back().due == slot_) {
                queue_.pop_back(); // two finished ones for one slot
                ++left_out_;
                real = slot_;
            } else {
                phases = slots > 1 ? slots - 1 : 0;
                const std::uint64_t on = slot_ + (phases + 1) * spacing_;
                real = target > on ? on + std::min((target - on) / 8, kMostShift) : on - std::min((on - target) / 8, kMostShift);
            }
        } else if (running) phases = slots_ - 1; // the one before it was shown as it came
        if (!a.blends || taken < kShortestPeriod) phases = 0;
        phases = std::min<std::uint64_t>(phases, kMostBetween);
        if (running) {
            const std::uint64_t wants = lasts(std::abs(odd_) >= kOdd ? length : std::max(length, a.period));
            if (wants > phases + 1) unplanned_ += wants - 1 - phases;
        }
        // One that is over before the later picture was even there cannot be shown by any host. So many of them are the source's doing as this
        // picture has lasted slots more than they do.
        std::uint64_t gap = usual && all > usual * spacing_ * 5 / 4 && phases + 1 > usual ? phases + 1 - usual : 0;
        const std::uint64_t first = real - phases * spacing_;
        for (std::uint64_t i = 0; i < phases; ++i) {
            const std::uint64_t due = first + i * spacing_;
            if (a.now > due + spacing_ / 2) {
                if (gap) { --gap; ++gaps_; } else ++left_out_;
                continue;
            }
            queue_.push_back({due, due + spacing_ / 2, number - 1, number, float(i + 1) / float(phases + 1), true});
        }
        finished(number, slot_ = real);
        return number;
    }
    // The next frame, out of the queue, however far away it is: to be made at once and shown when it is due. false: there is none.
    bool next(std::uint64_t now, InterpolatedFrame& out) {
        // What has come due behind it has taken its place: a host that stood still does not show everything it has missed.
        for (std::size_t i = queue_.size(); i-- > 1;)
            if (!queue_[i].made() && queue_[i].due <= now) {
                queue_.erase(queue_.begin(), queue_.begin() + std::ptrdiff_t(i));
                left_out_ += i;
                break;
            }
        while (!queue_.empty() && queue_.front().made() && now > queue_.front().expires) {
            queue_.pop_front();
            ++left_out_;
        }
        if (queue_.empty()) return false;
        out = queue_.front();
        queue_.pop_front();
        return true;
    }
    // Of all that waits, the newest finished picture alone, and at once: the source has paused or ends.
    void only_newest(std::uint64_t now) {
        if (queue_.empty()) return;
        InterpolatedFrame last = queue_.back(); // always a finished one
        left_out_ += queue_.size() - 1;
        queue_.clear();
        last.due = now;
        last.planned = false;
        queue_.push_back(last);
    }
    bool waiting() const { return !queue_.empty(); }
    // Pictures before this one are needed no more: neither by a frame that waits nor by the next picture. 0: there was none yet.
    std::uint64_t oldest() const { return queue_.empty() ? newest_ : std::min(queue_.front().from, newest_); }
    std::uint64_t newest() const { return newest_; }     // the number of the last one that has arrived
    // What a picture has not had of others before it, each of them under one name. left_out: planned, and over before the host came to it, a finished picture that has
    // been overtaken among them. gaps: over before anybody could have made it, as the source took longer for the later picture than for those before. unplanned:
    // fewer were planned than the period has room for, as the pictures came too unevenly, have two sizes, or came as fast as they are shown from a
    // source that says it is slower. A pause (more than 70 ms) and pictures that nothing is ever made of (at_once) count nowhere.
    std::uint64_t left_out() const { return left_out_; }
    std::uint64_t gaps() const { return gaps_; }
    std::uint64_t unplanned() const { return unplanned_; }
    std::uint64_t spacing() const { return spacing_; }

private:
    // kPause: longer than that and it is not the same movement. kLongestPeriod: 20 pictures a second, a little slow.
    static constexpr std::uint64_t kSecond = 1000000000, kPause = 70000000, kShortestPeriod = 11000000, kLongestPeriod = 52000000, kFar = 20000000;
    static constexpr int kAtRate = 8, kAtRateMost = 16, kOthers = 6, kOdd = 4;
    // How many slots a picture of this length has for certain. An eighth: 30 pictures a second on a display of 59.94 have two.
    std::uint64_t lasts(std::uint64_t length) const { return std::clamp<std::uint64_t>((length + spacing_ / 8) / spacing_, 1, kMostBetween + 1); }
    void finished(std::uint64_t number, std::uint64_t due, bool planned = true) { queue_.push_back({due, 0, number, number, 1.0f, planned}); }
    std::uint64_t spacing_;
    std::deque<InterpolatedFrame> queue_;
    std::uint64_t last_ = 0, last_source_ = 0, newest_ = 0, left_out_ = 0, gaps_ = 0, unplanned_ = 0;
    std::uint64_t base_ = 0, slot_ = 0;  // when the newest one was to be finished, and when it is due. 0: the next one begins anew
    std::uint32_t slots_ = 0;            // that a picture lasts, as the lead has it; 0: not known
    int other_ = 0, at_rate_ = 0;        // other_: how many pictures in a row were for another number of slots
    int odd_ = 0;                        // how many in a row were more than a quarter of a period off, below 0: as they came too soon
};

// Motion is looked for in pictures of at most so many rows, each texel of which is the average of a square of the finished
// picture: the search reaches 20 texels, which would be next to nothing in a picture of 3840. Returns the side of that square.
constexpr int interpolation_reduction(int height) { return height > 720 ? (height + 719) / 720 : 1; }
constexpr int kInterpolationTile = 8; // one motion for so many texels of the reduced picture, along each side

}  // namespace retro::presentation
